#include "CasinoShared.hpp"
#include "ledger/templates/Chart.hpp"

#include <algorithm>
#include <string>

namespace ledger::templates::casino
{

R bonusSettled(const CasinoBonusSettled& request) noexcept
{
  const MoneyConfig moneyConfig   = moneyConfigOf(request.bonus_balance()); // the casino's bonus balance being settled
  const std::optional<Funds>& cap = request.cashout_cap();                  // freespin mode: the cap, frozen now
  if (!inMoneyConfig(moneyConfig, cap))
  {
    return R::fail(notInBonusMoneyConfig());
  }
  const auto key = made(IdempotencyKey::create("wallet:" + request.bonus_id().value() + ":settle:" + request.settlement_id().value()));
  if (!key.value)
  {
    return R::fail(key.error);
  }
  const bool completed           = request.completed();
  const Amount bonusBalance      = +request.bonus_balance().amount();
  const CasinoWallet wallet      = walletOf(request.player_id(), moneyConfig, request.bonus_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account forfeitAccount   = houseBonusForfeitAccount(moneyConfig);
  // house_bonus_expense(campaign) pays the bonus money that becomes real.
  const Account expenseAccount = houseBonusExpenseAccount(moneyConfig, request.campaign_id());
  const Amount frozenCap       = cap ? +cap->amount() : 0;
  const auto planner           = [completed, frozenCap, bonusBalance, wallet, availableAccount, forfeitAccount, expenseAccount](const BalanceView& v) noexcept
  {
    const BonusState state = stateOf(v, wallet);
    if (state == BonusState::NotActive)
    {
      return rejected("the bonus is not active");
    }
    if (state == BonusState::Cancelled || (state == BonusState::Completed && !completed))
    {
      return planned({}); // a late settle of a cancelled bonus pays nothing
    }
    if (state == BonusState::Completed)
    {
      const Amount paid = std::min(bonusBalance, v.balance(wallet.allowance()));
      return moves({transferIfAny(expenseAccount, availableAccount, paid), transferIfAny(wallet.allowance(), wallet.allowance_source(), paid)});
    }

    // Live: this settle ends it. The principal is unlocked, the bonus no longer live.
    const Amount held      = v.balance(wallet.winnings());
    const Amount principal = v.balance(wallet.restricted());
    if (!completed)
    {
      return moves(
        {
          transferIfAny(wallet.restricted(), availableAccount, principal),
          transferIfAny(wallet.live(), wallet.slot_source(), 1),
          transferIfAny(wallet.slot(), wallet.slot_source(), 1),
          transferIfAny(wallet.winnings(), forfeitAccount, held),
          transferIfAny(wallet.allowance(), wallet.allowance_source(), v.balance(wallet.allowance())),
        },
        {wallet.winnings(), wallet.restricted(), wallet.live(), wallet.allowance()});
    }
    const Amount allowance    = v.balance(wallet.allowance()) + frozenCap;
    const Amount released     = std::min(held + bonusBalance, allowance);
    const Amount realReleased = std::min(held, released);
    const Amount bonusCredit  = released - realReleased;
    return moves(
      {
        transferIfAny(wallet.restricted(), availableAccount, principal),
        transferIfAny(wallet.live(), wallet.slot_source(), 1),
        transferIfAny(wallet.slot(), wallet.slot_source(), 1),
        transferIfAny(wallet.allowance_source(), wallet.allowance(), frozenCap),
        transferIfAny(wallet.winnings(), availableAccount, realReleased),
        transferIfAny(wallet.winnings(), forfeitAccount, held - realReleased),
        transferIfAny(expenseAccount, availableAccount, bonusCredit),
        transferIfAny(wallet.allowance(), wallet.allowance_source(), released),
      },
      {wallet.winnings(), wallet.restricted(), wallet.live()});
  };
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBonusSettled,
      .template_version = chart::version1(),
      .reason_id        = completed ? UpdateBalanceReason::CasinoBonusCompleted : UpdateBalanceReason::CasinoBonusForfeiture,
      .idempotency_key  = *key.value,
      .links            = {bonusLink(request.bonus_id()), campaignLink(request.campaign_id())},
      .reads            = walletReads(wallet, {availableAccount, forfeitAccount, expenseAccount}),
      .planner_input = std::to_string(bonusBalance) + ";" + (completed ? "completed" : "cancelled") + ";" + (cap ? std::to_string(cap->amount().value()) : ""),
    },
    planner);
}

} // namespace ledger::templates::casino
