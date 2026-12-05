#include "ledger/templates/chart.h"
#include "ledger/templates/payments.h"

#include <algorithm>
#include <stdexcept>

namespace ledger::templates::payments
{

using namespace chart;

namespace
{

void linkPayment(JournalEntrySpec& s, const std::string& uuid, const std::optional<std::string>& stateRow, const std::string& state)
{
  s.idempotencyKey = uuid + ":" + state;
  s.links.push_back(Link{ link::PaymentTransaction, uuid });
  if (stateRow)
    s.links.push_back(Link{ link::PaymentTransactionState, *stateRow });
}

AccountKey available(OwnerId p, Unit u)
{
  return playerKey(acct::PlayerAvailable, p, u);
}
AccountKey receivable(OwnerId p, Unit u)
{
  return playerKey(acct::PlayerReceivable, p, u);
}
AccountKey pending(OwnerId p, Unit u)
{
  return playerKey(acct::PlayerPendingWithdrawal, p, u);
}
AccountKey clearing(const std::string& provider, Unit u)
{
  return houseKey(acct::ProviderClearing, u, provider);
}

Amount debtOf(const BalanceView& v, const AccountKey& receivableKey)
{
  return std::max<Amount>(0, -v.balance(receivableKey));
}

// Splits `amount` coming from `from` between the player's debt and available money.
void creditRepayingDebt(Plan& plan, const BalanceView& v, const AccountKey& from, OwnerId player, Unit unit, Amount amount)
{
  Amount repay = std::min(amount, debtOf(v, receivable(player, unit)));
  plan.transfers.push_back(TransferSpec{ from, receivable(player, unit), repay, std::nullopt });
  plan.transfers.push_back(TransferSpec{ from, available(player, unit), amount - repay, std::nullopt });
}

std::string args(std::initializer_list<std::string> parts)
{
  std::string s;
  for (const auto& p : parts)
    s += p + ";";
  return s;
}

} // namespace

JournalEntrySpec depositApprove(const Meta& meta, const DepositArgs& a)
{
  if (a.amount <= 0)
    throw std::invalid_argument("deposit amount must be > 0");
  auto s = makeSpec(tpl::DepositApprove, meta);
  linkPayment(s, a.transactionUuid, a.stateRowId, a.state);
  if (a.houseAbsorbedFee > 0)
  {
    s.transfers.push_back(
      TransferSpec{ houseKey(acct::HousePspFeeExpense, a.unit, a.provider), clearing(a.provider, a.unit), a.houseAbsorbedFee, std::nullopt });
  }
  s.reads        = { receivable(a.player, a.unit), available(a.player, a.unit), clearing(a.provider, a.unit) };
  s.plannerInput = args({ std::to_string(a.player), a.provider, std::to_string(a.amount) });
  s.planner      = [a](const BalanceView& v)
  {
    Plan p;
    creditRepayingDebt(p, v, clearing(a.provider, a.unit), a.player, a.unit, a.amount);
    return p;
  };
  return s;
}

JournalEntrySpec depositHold(const Meta& meta, const DepositArgs& a)
{
  if (a.amount <= 0)
    throw std::invalid_argument("deposit amount must be > 0");
  auto s = makeSpec(tpl::DepositHold, meta);
  linkPayment(s, a.transactionUuid, a.stateRowId, a.state);
  s.transfers.push_back(
    TransferSpec{ clearing(a.provider, a.unit), playerKey(acct::PlayerDepositHold, a.player, a.unit, a.transactionUuid), a.amount, std::nullopt });
  return s;
}

JournalEntrySpec depositHoldRelease(const Meta& meta, const DepositArgs& a)
{
  auto s = makeSpec(tpl::DepositHoldRelease, meta);
  linkPayment(s, a.transactionUuid, a.stateRowId, a.state);
  AccountKey hold = playerKey(acct::PlayerDepositHold, a.player, a.unit, a.transactionUuid);
  s.reads         = { hold, receivable(a.player, a.unit), available(a.player, a.unit) };
  s.closeAfter    = { hold };
  s.plannerInput  = args({ std::to_string(a.player), a.transactionUuid });
  s.planner       = [a, hold](const BalanceView& v)
  {
    Amount held = v.balance(hold);
    if (held <= 0)
      return Plan::rejected("nothing held for " + a.transactionUuid);
    Plan p;
    creditRepayingDebt(p, v, hold, a.player, a.unit, held);
    return p;
  };
  return s;
}

JournalEntrySpec depositHoldRefund(const Meta& meta, const DepositArgs& a)
{
  auto s = makeSpec(tpl::DepositHoldRefund, meta);
  linkPayment(s, a.transactionUuid, a.stateRowId, a.state);
  AccountKey hold = playerKey(acct::PlayerDepositHold, a.player, a.unit, a.transactionUuid);
  AccountKey to   = clearing(a.provider, a.unit);
  s.reads         = { hold, to };
  s.closeAfter    = { hold };
  s.plannerInput  = args({ std::to_string(a.player), a.transactionUuid, a.provider });
  s.planner       = [a, hold, to](const BalanceView& v)
  {
    Amount held = v.balance(hold);
    if (held <= 0)
      return Plan::rejected("nothing held for " + a.transactionUuid);
    Plan p;
    p.transfers.push_back(TransferSpec{ hold, to, held, std::nullopt });
    return p;
  };
  return s;
}

JournalEntrySpec withdrawalRequest(const Meta& meta, const WithdrawalArgs& a)
{
  auto s = makeSpec(tpl::WithdrawalRequest, meta);
  linkPayment(s, a.transactionUuid, a.stateRowId, a.state.empty() ? "withdrawal_requested" : a.state);
  s.transfers.push_back(TransferSpec{ available(a.player, a.unit), pending(a.player, a.unit), a.amount, std::nullopt });
  if (a.bonusForfeiture > 0)
  {
    s.transfers.push_back(TransferSpec{ available(a.player, a.unit), houseKey(acct::HouseBonusForfeit, a.unit), a.bonusForfeiture, std::nullopt });
  }
  return s;
}

JournalEntrySpec withdrawalPaid(const Meta& meta, const WithdrawalArgs& a)
{
  if (a.feeToHouse < 0 || a.tax < 0 || a.feeToHouse + a.tax >= a.amount)
  {
    throw std::invalid_argument("fee and tax must be >= 0 and below the amount");
  }
  if (a.tax > 0 && a.taxCountry.empty())
    throw std::invalid_argument("tax needs a country");
  auto s = makeSpec(tpl::WithdrawalPaid, meta);
  linkPayment(s, a.transactionUuid, a.stateRowId, a.state.empty() ? "withdrawal_paid" : a.state);
  auto from = pending(a.player, a.unit);
  s.transfers.push_back(TransferSpec{ from, clearing(a.provider, a.unit), a.amount - a.feeToHouse - a.tax, std::nullopt });
  if (a.feeToHouse > 0)
  {
    s.transfers.push_back(TransferSpec{ from, houseKey(acct::HouseFeeIncome, a.unit, "0"), a.feeToHouse, std::nullopt });
  }
  if (a.tax > 0)
  {
    s.transfers.push_back(TransferSpec{ from, houseKey(acct::TaxPayable, a.unit, a.taxCountry), a.tax, std::nullopt });
  }
  return s;
}

JournalEntrySpec withdrawalReturn(const Meta& meta, const WithdrawalArgs& a)
{
  auto s = makeSpec(tpl::WithdrawalReturn, meta);
  linkPayment(s, a.transactionUuid, a.stateRowId, a.state.empty() ? "withdrawal_returned" : a.state);
  s.transfers.push_back(TransferSpec{ pending(a.player, a.unit), available(a.player, a.unit), a.amount, std::nullopt });
  return s;
}

JournalEntrySpec withdrawalWithhold(const Meta& meta, const WithdrawalArgs& a)
{
  auto s = makeSpec(tpl::WithdrawalWithhold, meta);
  linkPayment(s, a.transactionUuid, a.stateRowId, a.state.empty() ? "withdrawal_withheld" : a.state);
  s.transfers.push_back(
    TransferSpec{ pending(a.player, a.unit), playerKey(acct::PlayerWithheld, a.player, a.unit, a.transactionUuid), a.amount, std::nullopt });
  return s;
}

JournalEntrySpec chargeback(const Meta& meta, const ChargebackArgs& a)
{
  if (a.amount <= 0)
    throw std::invalid_argument("chargeback amount must be > 0");
  auto s = makeSpec(tpl::Chargeback, meta);
  linkPayment(s, a.transactionUuid, std::nullopt, "chargeback:" + a.providerStatus);
  AccountKey avail = available(a.player, a.unit), debt = receivable(a.player, a.unit), to = clearing(a.provider, a.unit);
  s.reads        = { avail, debt, to };
  s.plannerInput = args({ std::to_string(a.player), a.provider, std::to_string(a.amount) });
  s.planner      = [a, avail, debt, to](const BalanceView& v)
  {
    Amount fromAvailable = std::min(a.amount, std::max<Amount>(0, v.balance(avail)));
    Plan p;
    p.transfers.push_back(TransferSpec{ avail, to, fromAvailable, std::nullopt });
    p.transfers.push_back(TransferSpec{ debt, to, a.amount - fromAvailable, std::nullopt });
    return p;
  };
  return s;
}

JournalEntrySpec debtWriteOff(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::DebtWriteOff, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  AccountKey debt = receivable(player, unit), expense = houseKey(acct::HouseBadDebtExpense, unit);
  s.reads        = { debt, expense };
  s.plannerInput = std::to_string(player);
  s.planner      = [debt, expense](const BalanceView& v)
  {
    Amount owed = debtOf(v, debt);
    if (owed == 0)
      return Plan::rejected("no debt to write off");
    Plan p;
    p.transfers.push_back(TransferSpec{ expense, debt, owed, std::nullopt });
    return p;
  };
  return s;
}

JournalEntrySpec confiscate(const Meta& meta, const AccountKey& from, Amount amount, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::Confiscation, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  s.transfers.push_back(TransferSpec{ from, houseKey(acct::HouseConfiscation, from.unit), amount, std::nullopt });
  return s;
}

} // namespace ledger::templates::payments
