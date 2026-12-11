#include "ledger/templates/payments.h"

#include "ledger/templates/chart.h"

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

namespace deposit
{

R approved(const Meta& meta, const Args& a) noexcept
{
  const Unit unit = a.funds.unit;
  if (a.funds.amount <= 0)
  {
    return R::fail("deposit amount must be > 0");
  }
  if (!allIn(unit, {a.houseAbsorbedFee}))
  {
    return R::fail("the absorbed fee must be in the deposit's money type and currency");
  }
  const Amount fee = a.houseAbsorbedFee ? a.houseAbsorbedFee->amount : 0;
  return R::of(
    spec(JournalTemplate::DepositApproved,
         meta,
         {
           .idempotencyKey = paymentKey(a.transactionUuid, a.state),
           .links          = paymentLinks(a.transactionUuid, a.stateRowId, a.providerTxId),
           .transfers = fee > 0 ? std::vector<TransferSpec>{move(houseKey(AccountType::HousePspFeeExpense, unit, a.provider), clearing(a.provider, unit), fee)}
                                : std::vector<TransferSpec>{},
           .reads     = {debtAccount(a.player, unit), available(a.player, unit), clearing(a.provider, unit)},
           .planner =
             [a, unit](const BalanceView& v)
           {
             return creditRepayingDebt(v, clearing(a.provider, unit), a.player, unit, a.funds.amount);
           },
           .plannerInput = args({std::to_string(a.player), a.provider, std::to_string(a.funds.amount)}),
         }));
}

R held(const Meta& meta, const Args& a) noexcept
{
  const Unit unit = a.funds.unit;
  if (a.funds.amount <= 0)
  {
    return R::fail("deposit amount must be > 0");
  }
  return R::of(
    spec(JournalTemplate::DepositHeld,
         meta,
         {
           .idempotencyKey = paymentKey(a.transactionUuid, a.state),
           .links          = paymentLinks(a.transactionUuid, a.stateRowId, a.providerTxId),
           .transfers      = {move(clearing(a.provider, unit), playerKey(AccountType::PlayerDepositHold, a.player, unit, a.transactionUuid), a.funds.amount)},
         }));
}

JournalEntrySpec released(const Meta& meta, const Args& a) noexcept
{
  const Unit unit       = a.funds.unit;
  const AccountKey hold = playerKey(AccountType::PlayerDepositHold, a.player, unit, a.transactionUuid);
  return spec(JournalTemplate::DepositReleased,
              meta,
              {
                .idempotencyKey = paymentKey(a.transactionUuid, a.state),
                .links          = paymentLinks(a.transactionUuid, a.stateRowId, a.providerTxId),
                .reads          = {hold, debtAccount(a.player, unit), available(a.player, unit)},
                .planner =
                  [a, hold, unit](const BalanceView& v)
                {
                  const Amount held = v.balance(hold);
                  return held <= 0 ? Plan::rejected("nothing held for " + a.transactionUuid) : creditRepayingDebt(v, hold, a.player, unit, held);
                },
                .plannerInput = args({std::to_string(a.player), a.transactionUuid}),
                .closeAfter   = {hold},
              });
}

JournalEntrySpec refunded(const Meta& meta, const Args& a) noexcept
{
  const AccountKey hold = playerKey(AccountType::PlayerDepositHold, a.player, a.funds.unit, a.transactionUuid);
  const AccountKey to   = clearing(a.provider, a.funds.unit);
  return spec(JournalTemplate::DepositRefunded,
              meta,
              {
                .idempotencyKey = paymentKey(a.transactionUuid, a.state),
                .links          = paymentLinks(a.transactionUuid, a.stateRowId, a.providerTxId),
                .reads          = {hold, to},
                .planner =
                  [a, hold, to](const BalanceView& v)
                {
                  const Amount held = v.balance(hold);
                  return held <= 0 ? Plan::rejected("nothing held for " + a.transactionUuid) : Plan{.transfers = {move(hold, to, held)}};
                },
                .plannerInput = args({std::to_string(a.player), a.transactionUuid, a.provider}),
                .closeAfter   = {hold},
              });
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

R requested(const Meta& meta, const Args& a) noexcept
{
  const Unit unit = a.funds.unit;
  if (!allIn(unit, {a.bonusForfeiture}))
  {
    return R::fail("the bonus forfeiture must be in the withdrawal's money type and currency");
  }
  const Amount forfeited = amountOf(a.bonusForfeiture);
  return R::of(
    spec(JournalTemplate::WithdrawalRequested,
         meta,
         {
           .idempotencyKey = paymentKey(a.transactionUuid, a.state.empty() ? "withdrawal_requested" : a.state),
           .links          = paymentLinks(a.transactionUuid, a.stateRowId, a.providerTxId),
           .transfers      = forfeited > 0 ? std::vector<TransferSpec>{move(available(a.player, unit), pending(a.player, unit), a.funds.amount),
                                                                       move(available(a.player, unit), houseKey(AccountType::HouseBonusForfeit, unit), forfeited)}
                                           : std::vector<TransferSpec>{move(available(a.player, unit), pending(a.player, unit), a.funds.amount)},
         }));
}

R paid(const Meta& meta, const Args& a) noexcept
{
  const Unit unit = a.funds.unit;
  if (!allIn(unit, {a.feeToHouse, a.tax}))
  {
    return R::fail("fee and tax must be in the withdrawal's money type and currency");
  }
  const Amount fee = amountOf(a.feeToHouse);
  const Amount tax = amountOf(a.tax);
  // fee >= amount first, so amount - fee can't overflow; fee + tax could.
  if (fee < 0 || tax < 0 || fee >= a.funds.amount || tax >= a.funds.amount - fee)
  {
    return R::fail("fee and tax must be >= 0 and below the amount");
  }
  if (tax > 0 && a.taxCountry.empty())
  {
    return R::fail("tax needs a country");
  }
  const AccountKey from = pending(a.player, unit);
  // Zero-amount parts are left out: a transfer moves something.
  const auto parts = [&]
  {
    std::vector<TransferSpec> t{move(from, clearing(a.provider, unit), a.funds.amount - fee - tax)};
    if (fee > 0)
    {
      t.push_back(move(from, houseKey(AccountType::HouseFeeIncome, unit, "0"), fee));
    }
    if (tax > 0)
    {
      t.push_back(move(from, houseKey(AccountType::TaxPayable, unit, a.taxCountry), tax));
    }
    return t;
  }();
  return R::of(spec(JournalTemplate::WithdrawalPaid,
                    meta,
                    {
                      .idempotencyKey = paymentKey(a.transactionUuid, a.state.empty() ? "withdrawal_paid" : a.state),
                      .links          = paymentLinks(a.transactionUuid, a.stateRowId, a.providerTxId),
                      .transfers      = parts,
                    }));
}

JournalEntrySpec returned(const Meta& meta, const Args& a) noexcept
{
  return spec(JournalTemplate::WithdrawalReturned,
              meta,
              {
                .idempotencyKey = paymentKey(a.transactionUuid, a.state.empty() ? "withdrawal_returned" : a.state),
                .links          = paymentLinks(a.transactionUuid, a.stateRowId, a.providerTxId),
                .transfers      = {move(pending(a.player, a.funds.unit), available(a.player, a.funds.unit), a.funds.amount)},
              });
}

JournalEntrySpec withheld(const Meta& meta, const Args& a) noexcept
{
  return spec(
    JournalTemplate::WithdrawalWithheld,
    meta,
    {
      .idempotencyKey = paymentKey(a.transactionUuid, a.state.empty() ? "withdrawal_withheld" : a.state),
      .links          = paymentLinks(a.transactionUuid, a.stateRowId, a.providerTxId),
      .transfers = {move(pending(a.player, a.funds.unit), playerKey(AccountType::PlayerWithheld, a.player, a.funds.unit, a.transactionUuid), a.funds.amount)},
    });
}

} // namespace withdrawal

namespace deposit
{

R chargedBack(const Meta& meta, const ChargebackArgs& a) noexcept
{
  if (a.funds.amount <= 0)
  {
    return R::fail("chargeback amount must be > 0");
  }
  const AccountKey avail = available(a.player, a.funds.unit);
  const AccountKey debt  = debtAccount(a.player, a.funds.unit);
  const AccountKey to    = clearing(a.provider, a.funds.unit);
  return R::of(spec(JournalTemplate::DepositChargedBack,
                    meta,
                    {
                      .idempotencyKey = paymentKey(a.transactionUuid, "chargeback:" + a.providerStatus),
                      .links          = paymentLinks(a.transactionUuid, std::nullopt, a.providerTxId),
                      .reads          = {avail, debt, to},
                      .planner =
                        [a, avail, debt, to](const BalanceView& v)
                      {
                        const Amount fromAvailable = std::min(a.funds.amount, std::max<Amount>(0, v.balance(avail)));
                        return Plan{.transfers = {move(avail, to, fromAvailable), move(debt, to, a.funds.amount - fromAvailable)}};
                      },
                      .plannerInput = args({std::to_string(a.player), a.provider, std::to_string(a.funds.amount)}),
                    }));
}

} // namespace deposit

namespace debt
{

JournalEntrySpec writtenOff(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey) noexcept
{
  const AccountKey debt    = debtAccount(player, unit);
  const AccountKey expense = houseKey(AccountType::HouseBadDebtExpense, unit);
  return spec(JournalTemplate::DebtWrittenOff,
              meta,
              {
                .idempotencyKey = std::move(idempotencyKey),
                .reads          = {debt, expense},
                .planner =
                  [debt, expense](const BalanceView& v)
                {
                  const Amount owed = debtOf(v, debt);
                  return owed == 0 ? Plan::rejected("no debt to write off") : Plan{.transfers = {move(expense, debt, owed)}};
                },
                .plannerInput = std::to_string(player),
              });
}

} // namespace debt

namespace funds
{

R confiscated(const Meta& meta, const AccountKey& from, const Funds& funds, std::string idempotencyKey) noexcept
{
  if (funds.unit != from.unit)
  {
    return R::fail("the confiscated funds must be in the account's money type and currency");
  }
  return R::of(spec(JournalTemplate::FundsConfiscated,
                    meta,
                    {
                      .idempotencyKey = std::move(idempotencyKey),
                      .transfers      = {move(from, houseKey(AccountType::HouseConfiscation, from.unit), funds.amount)},
                    }));
}

} // namespace funds

} // namespace ledger::templates
