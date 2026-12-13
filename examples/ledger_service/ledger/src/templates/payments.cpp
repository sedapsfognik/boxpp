#include "ledger/templates/payments.h"

#include "ledger/templates/chart.h"
#include "ledger/templates/requests.h"

#include <algorithm>

namespace ledger::templates
{

using namespace chart;

namespace
{

using R = Result<JournalEntrySpec>;

// The key and links of a payment entry: "{transaction uuid}:{money-moving state}".
std::string paymentKey(const std::string& uuid, const std::string& state) noexcept
{
  return uuid + ":" + state;
}

std::vector<Link> paymentLinks(const std::string& uuid, const std::optional<std::string>& stateRow, const std::optional<std::string>& providerTx) noexcept
{
  std::vector<Link> links{Link{
    .type = LinkType::PaymentTransaction,
    .ref  = uuid,
  }};
  if (stateRow)
  {
    links.push_back(Link{
      .type = LinkType::PaymentTransactionState,
      .ref  = *stateRow,
    });
  }
  if (providerTx)
  {
    links.push_back(Link{
      .type = LinkType::ProviderTx,
      .ref  = *providerTx,
    });
  }
  return links;
}

AccountKey available(OwnerId p, Unit u) noexcept
{
  return playerKey(AccountType::PlayerAvailable, p, u);
}

AccountKey debtAccount(OwnerId p, Unit u) noexcept
{
  return playerKey(AccountType::PlayerDebt, p, u);
}

AccountKey pending(OwnerId p, Unit u) noexcept
{
  return playerKey(AccountType::PlayerPendingWithdrawal, p, u);
}

AccountKey clearing(const std::string& provider, Unit u) noexcept
{
  return houseKey(AccountType::ProviderClearing, u, provider);
}

Amount debtOf(const BalanceView& v, const AccountKey& debtKey) noexcept
{
  return std::max<Amount>(0, -v.balance(debtKey));
}

TransferSpec move(const AccountKey& from, const AccountKey& to, Amount amount) noexcept
{
  return TransferSpec{
    .from     = from,
    .to       = to,
    .amount   = amount,
    .groupRef = std::nullopt,
  };
}

// `amount` coming from `from`, split between the player's debt and available money.
Plan creditRepayingDebt(const BalanceView& v, const AccountKey& from, OwnerId player, Unit unit, Amount amount) noexcept
{
  const Amount repay = std::min(amount, debtOf(v, debtAccount(player, unit)));
  return Plan{.transfers = {move(from, debtAccount(player, unit), repay), move(from, available(player, unit), amount - repay)}};
}

std::string args(std::initializer_list<std::string> parts) noexcept
{
  std::string s;
  for (const auto& p : parts)
  {
    s += p + ";";
  }
  return s;
}

} // namespace

namespace
{

// What every payment request carries (Payment, PaymentHold), as the engine's values.
struct PaymentParts
{
  OwnerId player = 0;
  std::string provider; // the provider's name: the ref of its provider_clearing account
  std::string transactionUuid;
  std::optional<std::string> providerTxId = std::nullopt; // linked as ProviderTx when the request has it
};

template<class P>
PaymentParts paymentOf(const P& request) noexcept
{
  return PaymentParts{
    .player          = request.player_id().value(),
    .provider        = ledger_api::toStringStd(request.provider()),
    .transactionUuid = request.transaction_id().value(),
    .providerTxId    = textOf(request.provider_tx_id()),
  };
}

// The money-moving state of the key: the caller's, else the operation's own.
std::string stateOr(const std::string& state, const char* own) noexcept
{
  return state.empty() ? std::string(own) : state;
}

} // namespace

namespace deposit
{

R approved(const Meta& meta, const DepositApproved& request, const Extras& extras) noexcept
{
  const Result<Funds> money = required(fundsOf(request.funds()), "funds");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p = paymentOf(request);
  const Amount amount  = money.value->amount;
  const Unit unit      = money.value->unit;
  if (amount <= 0)
  {
    return R::fail("deposit amount must be > 0");
  }
  if (!allIn(unit, {extras.houseAbsorbedFee}))
  {
    return R::fail("the absorbed fee must be in the deposit's money type and currency");
  }
  const Amount fee = extras.houseAbsorbedFee ? extras.houseAbsorbedFee->amount : 0;
  return R::of(
    spec(JournalTemplate::DepositApproved,
         meta,
         {
           .idempotencyKey = paymentKey(p.transactionUuid, stateOr(extras.state, "deposit_approved")),
           .links          = paymentLinks(p.transactionUuid, extras.stateRowId, p.providerTxId),
           .transfers = fee > 0 ? std::vector<TransferSpec>{move(houseKey(AccountType::HousePspFeeExpense, unit, p.provider), clearing(p.provider, unit), fee)}
                                : std::vector<TransferSpec>{},
           .reads     = {debtAccount(p.player, unit), available(p.player, unit), clearing(p.provider, unit)},
           .planner =
             [p, unit, amount](const BalanceView& v) noexcept
           {
             return creditRepayingDebt(v, clearing(p.provider, unit), p.player, unit, amount);
           },
           .plannerInput = args({std::to_string(p.player), p.provider, std::to_string(amount)}),
         }));
}

R held(const Meta& meta, const DepositHeld& request, const Extras& extras) noexcept
{
  const Result<Funds> money = required(fundsOf(request.funds()), "funds");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p = paymentOf(request);
  const Amount amount  = money.value->amount;
  const Unit unit      = money.value->unit;
  if (amount <= 0)
  {
    return R::fail("deposit amount must be > 0");
  }
  return R::of(spec(JournalTemplate::DepositHeld,
                    meta,
                    {
                      .idempotencyKey = paymentKey(p.transactionUuid, stateOr(extras.state, "deposit_held")),
                      .links          = paymentLinks(p.transactionUuid, extras.stateRowId, p.providerTxId),
                      .transfers = {move(clearing(p.provider, unit), playerKey(AccountType::PlayerDepositHold, p.player, unit, p.transactionUuid), amount)},
                    }));
}

R released(const Meta& meta, const DepositReleased& request, const Extras& extras) noexcept
{
  const Result<Unit> money = required(unitOf(request.money_config()), "money_config");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p  = paymentOf(request);
  const Unit unit       = *money.value;
  const AccountKey hold = playerKey(AccountType::PlayerDepositHold, p.player, unit, p.transactionUuid);
  return R::of(spec(JournalTemplate::DepositReleased,
                    meta,
                    {
                      .idempotencyKey = paymentKey(p.transactionUuid, stateOr(extras.state, "deposit_released")),
                      .links          = paymentLinks(p.transactionUuid, extras.stateRowId, p.providerTxId),
                      .reads          = {hold, debtAccount(p.player, unit), available(p.player, unit)},
                      .planner =
                        [p, hold, unit](const BalanceView& v) noexcept
                      {
                        const Amount held = v.balance(hold);
                        return held <= 0 ? Plan::rejected("nothing held for " + p.transactionUuid) : creditRepayingDebt(v, hold, p.player, unit, held);
                      },
                      .plannerInput = args({std::to_string(p.player), p.transactionUuid}),
                      .closeAfter   = {hold},
                    }));
}

R refunded(const Meta& meta, const DepositRefunded& request, const Extras& extras) noexcept
{
  const Result<Unit> money = required(unitOf(request.money_config()), "money_config");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p  = paymentOf(request);
  const AccountKey hold = playerKey(AccountType::PlayerDepositHold, p.player, *money.value, p.transactionUuid);
  const AccountKey to   = clearing(p.provider, *money.value);
  return R::of(spec(JournalTemplate::DepositRefunded,
                    meta,
                    {
                      .idempotencyKey = paymentKey(p.transactionUuid, stateOr(extras.state, "deposit_refunded")),
                      .links          = paymentLinks(p.transactionUuid, extras.stateRowId, p.providerTxId),
                      .reads          = {hold, to},
                      .planner =
                        [p, hold, to](const BalanceView& v) noexcept
                      {
                        const Amount held = v.balance(hold);
                        return held <= 0 ? Plan::rejected("nothing held for " + p.transactionUuid) : Plan{.transfers = {move(hold, to, held)}};
                      },
                      .plannerInput = args({std::to_string(p.player), p.transactionUuid, p.provider}),
                      .closeAfter   = {hold},
                    }));
}

} // namespace deposit

namespace
{
Amount amountOf(const std::optional<Funds>& f) noexcept
{
  return f ? f->amount : 0;
}
} // namespace

namespace withdrawal
{

R requested(const Meta& meta, const WithdrawalRequested& request, const Extras& extras) noexcept
{
  const Result<Funds> money = required(fundsOf(request.funds()), "funds");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p                       = paymentOf(request);
  const Amount amount                        = money.value->amount;
  const Unit unit                            = money.value->unit;
  const std::optional<Funds> bonusForfeiture = fundsOf(request.bonus_forfeiture());
  if (!allIn(unit, {bonusForfeiture}))
  {
    return R::fail("the bonus forfeiture must be in the withdrawal's money type and currency");
  }
  const Amount forfeited = amountOf(bonusForfeiture);
  return R::of(
    spec(JournalTemplate::WithdrawalRequested,
         meta,
         {
           .idempotencyKey = paymentKey(p.transactionUuid, stateOr(extras.state, "withdrawal_requested")),
           .links          = paymentLinks(p.transactionUuid, extras.stateRowId, p.providerTxId),
           .transfers      = forfeited > 0 ? std::vector<TransferSpec>{move(available(p.player, unit), pending(p.player, unit), amount),
                                                                       move(available(p.player, unit), houseKey(AccountType::HouseBonusForfeit, unit), forfeited)}
                                           : std::vector<TransferSpec>{move(available(p.player, unit), pending(p.player, unit), amount)},
         }));
}

R paid(const Meta& meta, const WithdrawalPaid& request, const Extras& extras) noexcept
{
  const Result<Funds> money = required(fundsOf(request.funds()), "funds");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p                  = paymentOf(request);
  const Amount amount                   = money.value->amount;
  const Unit unit                       = money.value->unit;
  const std::optional<Funds> feeToHouse = fundsOf(request.fee_to_house());
  if (!allIn(unit, {feeToHouse, extras.tax}))
  {
    return R::fail("fee and tax must be in the withdrawal's money type and currency");
  }
  const Amount fee = amountOf(feeToHouse);
  const Amount tax = amountOf(extras.tax);
  // fee >= amount first, so amount - fee can't overflow; fee + tax could.
  if (fee < 0 || tax < 0 || fee >= amount || tax >= amount - fee)
  {
    return R::fail("fee and tax must be >= 0 and below the amount");
  }
  if (tax > 0 && extras.taxCountry.empty())
  {
    return R::fail("tax needs a country");
  }
  const AccountKey from = pending(p.player, unit);
  // Zero-amount parts are left out: a transfer moves something.
  const auto parts = [&]() noexcept
  {
    std::vector<TransferSpec> t{move(from, clearing(p.provider, unit), amount - fee - tax)};
    if (fee > 0)
    {
      t.push_back(move(from, houseKey(AccountType::HouseFeeIncome, unit, "0"), fee));
    }
    if (tax > 0)
    {
      t.push_back(move(from, houseKey(AccountType::TaxPayable, unit, extras.taxCountry), tax));
    }
    return t;
  }();
  return R::of(spec(JournalTemplate::WithdrawalPaid,
                    meta,
                    {
                      .idempotencyKey = paymentKey(p.transactionUuid, stateOr(extras.state, "withdrawal_paid")),
                      .links          = paymentLinks(p.transactionUuid, extras.stateRowId, p.providerTxId),
                      .transfers      = parts,
                    }));
}

R returned(const Meta& meta, const WithdrawalReturned& request, const Extras& extras) noexcept
{
  const Result<Funds> money = required(fundsOf(request.funds()), "funds");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p = paymentOf(request);
  const Unit unit      = money.value->unit;
  return R::of(spec(JournalTemplate::WithdrawalReturned,
                    meta,
                    {
                      .idempotencyKey = paymentKey(p.transactionUuid, stateOr(extras.state, "withdrawal_returned")),
                      .links          = paymentLinks(p.transactionUuid, extras.stateRowId, p.providerTxId),
                      .transfers      = {move(pending(p.player, unit), available(p.player, unit), money.value->amount)},
                    }));
}

R withheld(const Meta& meta, const WithdrawalWithheld& request, const Extras& extras) noexcept
{
  const Result<Funds> money = required(fundsOf(request.funds()), "funds");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p = paymentOf(request);
  const Unit unit      = money.value->unit;
  return R::of(
    spec(JournalTemplate::WithdrawalWithheld,
         meta,
         {
           .idempotencyKey = paymentKey(p.transactionUuid, stateOr(extras.state, "withdrawal_withheld")),
           .links          = paymentLinks(p.transactionUuid, extras.stateRowId, p.providerTxId),
           .transfers      = {move(pending(p.player, unit), playerKey(AccountType::PlayerWithheld, p.player, unit, p.transactionUuid), money.value->amount)},
         }));
}

} // namespace withdrawal

namespace deposit
{

R chargedBack(const Meta& meta, const DepositChargedBack& request) noexcept
{
  const Result<Funds> money = required(fundsOf(request.funds()), "funds");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const PaymentParts p = paymentOf(request);
  const Amount amount  = money.value->amount;
  const Unit unit      = money.value->unit;
  if (amount <= 0)
  {
    return R::fail("chargeback amount must be > 0");
  }
  const AccountKey avail = available(p.player, unit);
  const AccountKey debt  = debtAccount(p.player, unit);
  const AccountKey to    = clearing(p.provider, unit);
  return R::of(spec(JournalTemplate::DepositChargedBack,
                    meta,
                    {
                      .idempotencyKey = paymentKey(p.transactionUuid, "chargeback:" + request.provider_status().value()),
                      .links          = paymentLinks(p.transactionUuid, std::nullopt, p.providerTxId),
                      .reads          = {avail, debt, to},
                      .planner =
                        [amount, avail, debt, to](const BalanceView& v) noexcept
                      {
                        const Amount fromAvailable = std::min(amount, std::max<Amount>(0, v.balance(avail)));
                        return Plan{.transfers = {move(avail, to, fromAvailable), move(debt, to, amount - fromAvailable)}};
                      },
                      .plannerInput = args({std::to_string(p.player), p.provider, std::to_string(amount)}),
                    }));
}

} // namespace deposit

namespace debt
{

R writtenOff(const Meta& meta, const DebtWrittenOff& request) noexcept
{
  const Result<Unit> unit = required(unitOf(request.money_config()), "money_config");
  if (!unit.value)
  {
    return R::fail(unit.error);
  }
  const OwnerId player     = request.player_id().value();
  const AccountKey debt    = debtAccount(player, *unit.value);
  const AccountKey expense = houseKey(AccountType::HouseBadDebtExpense, *unit.value);
  return R::of(spec(JournalTemplate::DebtWrittenOff,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .reads          = {debt, expense},
                      .planner =
                        [debt, expense](const BalanceView& v) noexcept
                      {
                        const Amount owed = debtOf(v, debt);
                        return owed == 0 ? Plan::rejected("no debt to write off") : Plan{.transfers = {move(expense, debt, owed)}};
                      },
                      .plannerInput = std::to_string(player),
                    }));
}

} // namespace debt

namespace funds
{

R confiscated(const Meta& meta, const FundsConfiscated& request) noexcept
{
  const Result<Funds> money = required(fundsOf(request.funds()), "funds");
  if (!money.value)
  {
    return R::fail(money.error);
  }
  const OwnerId player                          = request.player_id().value();
  const Unit unit                               = money.value->unit;
  const std::optional<boxpp::Uuid>& transaction = request.transaction_id();
  const std::optional<AccountKey> from          = [&]() noexcept -> std::optional<AccountKey>
  {
    switch (request.from())
    {
      case ledger_api::ConfiscatedFrom::Available:
        return playerKey(AccountType::PlayerAvailable, player, unit);
      case ledger_api::ConfiscatedFrom::PendingWithdrawal:
        return playerKey(AccountType::PlayerPendingWithdrawal, player, unit);
      case ledger_api::ConfiscatedFrom::Withheld:
        return transaction ? std::optional<AccountKey>(playerKey(AccountType::PlayerWithheld, player, unit, transaction->value())) : std::nullopt;
      default:
        return std::nullopt;
    }
  }();
  if (!from)
  {
    return R::fail("a withheld confiscation names the withdrawal's transaction");
  }
  if (money.value->unit != from->unit)
  {
    return R::fail("the confiscated funds must be in the account's money type and currency");
  }
  return R::of(spec(JournalTemplate::FundsConfiscated,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .transfers      = {move(*from, houseKey(AccountType::HouseConfiscation, from->unit), money.value->amount)},
                    }));
}

} // namespace funds

} // namespace ledger::templates
