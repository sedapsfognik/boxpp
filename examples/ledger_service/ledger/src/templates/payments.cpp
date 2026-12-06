#include "ledger/templates/payments.h"

#include "ledger/templates/chart.h"

#include <algorithm>

namespace ledger::templates::payments
{

using namespace chart;

namespace
{

using R = Result<JournalEntrySpec>;

// The key and links of a payment entry: "{transaction uuid}:{money-moving state}".
std::string paymentKey(const std::string& uuid, const std::string& state)
{
  return uuid + ":" + state;
}
std::vector<Link> paymentLinks(const std::string& uuid, const std::optional<std::string>& stateRow)
{
  return stateRow ? std::vector<Link>{Link{
                                        .type = LinkType::PaymentTransaction,
                                        .ref  = uuid,
                                      },
                                      Link{
                                        .type = LinkType::PaymentTransactionState,
                                        .ref  = *stateRow,
                                      }}
                  : std::vector<Link>{Link{
                      .type = LinkType::PaymentTransaction,
                      .ref  = uuid,
                    }};
}

AccountKey available(OwnerId p, Unit u)
{
  return playerKey(AccountType::PlayerAvailable, p, u);
}
AccountKey receivable(OwnerId p, Unit u)
{
  return playerKey(AccountType::PlayerReceivable, p, u);
}
AccountKey pending(OwnerId p, Unit u)
{
  return playerKey(AccountType::PlayerPendingWithdrawal, p, u);
}
AccountKey clearing(const std::string& provider, Unit u)
{
  return houseKey(AccountType::ProviderClearing, u, provider);
}

Amount debtOf(const BalanceView& v, const AccountKey& receivableKey)
{
  return std::max<Amount>(0, -v.balance(receivableKey));
}

TransferSpec move(const AccountKey& from, const AccountKey& to, Amount amount)
{
  return TransferSpec{
    .from     = from,
    .to       = to,
    .amount   = amount,
    .groupRef = std::nullopt,
  };
}

// `amount` coming from `from`, split between the player's debt and available money.
Plan creditRepayingDebt(const BalanceView& v, const AccountKey& from, OwnerId player, Unit unit, Amount amount)
{
  const Amount repay = std::min(amount, debtOf(v, receivable(player, unit)));
  return Plan{.transfers = {move(from, receivable(player, unit), repay), move(from, available(player, unit), amount - repay)}};
}

std::string args(std::initializer_list<std::string> parts)
{
  std::string s;
  for (const auto& p : parts)
  {
    s += p + ";";
  }
  return s;
}

} // namespace

R depositApprove(const Meta& meta, const DepositArgs& a)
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
    spec(JournalTemplate::DepositApprove,
         meta,
         {
           .idempotencyKey = paymentKey(a.transactionUuid, a.state),
           .links          = paymentLinks(a.transactionUuid, a.stateRowId),
           .transfers = fee > 0 ? std::vector<TransferSpec>{move(houseKey(AccountType::HousePspFeeExpense, unit, a.provider), clearing(a.provider, unit), fee)}
                                : std::vector<TransferSpec>{},
           .reads     = {receivable(a.player, unit), available(a.player, unit), clearing(a.provider, unit)},
           .planner =
             [a, unit](const BalanceView& v)
           {
             return creditRepayingDebt(v, clearing(a.provider, unit), a.player, unit, a.funds.amount);
           },
           .plannerInput = args({std::to_string(a.player), a.provider, std::to_string(a.funds.amount)}),
         }));
}

R depositHold(const Meta& meta, const DepositArgs& a)
{
  const Unit unit = a.funds.unit;
  if (a.funds.amount <= 0)
  {
    return R::fail("deposit amount must be > 0");
  }
  return R::of(
    spec(JournalTemplate::DepositHold,
         meta,
         {
           .idempotencyKey = paymentKey(a.transactionUuid, a.state),
           .links          = paymentLinks(a.transactionUuid, a.stateRowId),
           .transfers      = {move(clearing(a.provider, unit), playerKey(AccountType::PlayerDepositHold, a.player, unit, a.transactionUuid), a.funds.amount)},
         }));
}

JournalEntrySpec depositHoldRelease(const Meta& meta, const DepositArgs& a)
{
  const Unit unit       = a.funds.unit;
  const AccountKey hold = playerKey(AccountType::PlayerDepositHold, a.player, unit, a.transactionUuid);
  return spec(JournalTemplate::DepositHoldRelease,
              meta,
              {
                .idempotencyKey = paymentKey(a.transactionUuid, a.state),
                .links          = paymentLinks(a.transactionUuid, a.stateRowId),
                .reads          = {hold, receivable(a.player, unit), available(a.player, unit)},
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

JournalEntrySpec depositHoldRefund(const Meta& meta, const DepositArgs& a)
{
  const AccountKey hold = playerKey(AccountType::PlayerDepositHold, a.player, a.funds.unit, a.transactionUuid);
  const AccountKey to   = clearing(a.provider, a.funds.unit);
  return spec(JournalTemplate::DepositHoldRefund,
              meta,
              {
                .idempotencyKey = paymentKey(a.transactionUuid, a.state),
                .links          = paymentLinks(a.transactionUuid, a.stateRowId),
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

namespace
{
Amount amountOf(const std::optional<Funds>& f)
{
  return f ? f->amount : 0;
}
} // namespace

R withdrawalRequest(const Meta& meta, const WithdrawalArgs& a)
{
  const Unit unit = a.funds.unit;
  if (!allIn(unit, {a.bonusForfeiture}))
  {
    return R::fail("the bonus forfeiture must be in the withdrawal's money type and currency");
  }
  const Amount forfeited = amountOf(a.bonusForfeiture);
  return R::of(
    spec(JournalTemplate::WithdrawalRequest,
         meta,
         {
           .idempotencyKey = paymentKey(a.transactionUuid, a.state.empty() ? "withdrawal_requested" : a.state),
           .links          = paymentLinks(a.transactionUuid, a.stateRowId),
           .transfers      = forfeited > 0 ? std::vector<TransferSpec>{move(available(a.player, unit), pending(a.player, unit), a.funds.amount),
                                                                       move(available(a.player, unit), houseKey(AccountType::HouseBonusForfeit, unit), forfeited)}
                                           : std::vector<TransferSpec>{move(available(a.player, unit), pending(a.player, unit), a.funds.amount)},
         }));
}

R withdrawalPaid(const Meta& meta, const WithdrawalArgs& a)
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
                      .links          = paymentLinks(a.transactionUuid, a.stateRowId),
                      .transfers      = parts,
                    }));
}

JournalEntrySpec withdrawalReturn(const Meta& meta, const WithdrawalArgs& a)
{
  return spec(JournalTemplate::WithdrawalReturn,
              meta,
              {
                .idempotencyKey = paymentKey(a.transactionUuid, a.state.empty() ? "withdrawal_returned" : a.state),
                .links          = paymentLinks(a.transactionUuid, a.stateRowId),
                .transfers      = {move(pending(a.player, a.funds.unit), available(a.player, a.funds.unit), a.funds.amount)},
              });
}

JournalEntrySpec withdrawalWithhold(const Meta& meta, const WithdrawalArgs& a)
{
  return spec(
    JournalTemplate::WithdrawalWithhold,
    meta,
    {
      .idempotencyKey = paymentKey(a.transactionUuid, a.state.empty() ? "withdrawal_withheld" : a.state),
      .links          = paymentLinks(a.transactionUuid, a.stateRowId),
      .transfers = {move(pending(a.player, a.funds.unit), playerKey(AccountType::PlayerWithheld, a.player, a.funds.unit, a.transactionUuid), a.funds.amount)},
    });
}

R chargeback(const Meta& meta, const ChargebackArgs& a)
{
  if (a.funds.amount <= 0)
  {
    return R::fail("chargeback amount must be > 0");
  }
  const AccountKey avail = available(a.player, a.funds.unit);
  const AccountKey debt  = receivable(a.player, a.funds.unit);
  const AccountKey to    = clearing(a.provider, a.funds.unit);
  return R::of(spec(JournalTemplate::Chargeback,
                    meta,
                    {
                      .idempotencyKey = paymentKey(a.transactionUuid, "chargeback:" + a.providerStatus),
                      .links          = paymentLinks(a.transactionUuid, std::nullopt),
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

JournalEntrySpec debtWriteOff(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey)
{
  const AccountKey debt    = receivable(player, unit);
  const AccountKey expense = houseKey(AccountType::HouseBadDebtExpense, unit);
  return spec(JournalTemplate::DebtWriteOff,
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

R confiscate(const Meta& meta, const AccountKey& from, const Funds& funds, std::string idempotencyKey)
{
  if (funds.unit != from.unit)
  {
    return R::fail("the confiscated funds must be in the account's money type and currency");
  }
  return R::of(spec(JournalTemplate::Confiscation,
                    meta,
                    {
                      .idempotencyKey = std::move(idempotencyKey),
                      .transfers      = {move(from, houseKey(AccountType::HouseConfiscation, from.unit), funds.amount)},
                    }));
}

} // namespace ledger::templates::payments
