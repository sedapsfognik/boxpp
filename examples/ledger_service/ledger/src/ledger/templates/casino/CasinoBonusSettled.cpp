#include "ledger/core/AsResult.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/RefusalWords.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/casino/CasinoWallets.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"

#include <algorithm>
#include <string>

namespace ledger::templates::casino
{

Result<JournalEntrySpec> bonusSettled(const CasinoBonusSettled& request) noexcept
{
  const MoneyConfig moneyConfig   = moneyConfigOf(request.bonus_balance()); // the casino's bonus balance being settled
  const std::optional<Funds>& cap = request.cashout_cap();                  // freespin mode: the cap, frozen now
  if (!inMoneyConfig(cap, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail(notInBonusMoneyConfig());
  }
  const auto key = asResult(IdempotencyKey::create("wallet:" + request.bonus_id().value() + ":settle:" + request.settlement_id().value()));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const bool completed           = request.completed();
  const Amount bonusBalance      = +request.bonus_balance().amount();
  const CasinoWallet wallet      = walletOf(request.player_id(), moneyConfig, request.bonus_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account forfeitAccount   = houseBonusForfeitAccount(moneyConfig);
  // house_bonus_expense(campaign) pays the bonus money that becomes real.
  const Account expenseAccount = houseBonusExpenseAccount(moneyConfig, request.campaign_id());
  const Amount frozenCap       = cap ? +cap->amount() : 0;
  const auto planner = [completed, frozenCap, bonusBalance, wallet, availableAccount, forfeitAccount, expenseAccount](const BalanceView& balances) noexcept
  {
    const CasinoBonusState state = stateOf(balances, wallet);
    if (state == CasinoBonusState::NotActive)
    {
      return rejected("the bonus is not active");
    }
    if (state == CasinoBonusState::Cancelled || (state == CasinoBonusState::Completed && !completed))
    {
      return planned({}); // a late settle of a cancelled bonus pays nothing
    }
    if (state == CasinoBonusState::Completed)
    {
      const Amount paid = std::min(bonusBalance, balances.balance(wallet.allowance()));
      return moves({transferIfAny(expenseAccount, availableAccount, paid), transferIfAny(wallet.allowance(), wallet.allowance_source(), paid)});
    }

    // Live: this settle ends it. The principal is unlocked, the bonus no longer live.
    const Amount held      = balances.balance(wallet.winnings());
    const Amount principal = balances.balance(wallet.restricted());
    if (!completed)
    {
      return moves(
        {
          transferIfAny(wallet.restricted(), availableAccount, principal),
          transferIfAny(wallet.live(), wallet.slot_source(), 1),
          transferIfAny(wallet.slot(), wallet.slot_source(), 1),
          transferIfAny(wallet.winnings(), forfeitAccount, held),
          transferIfAny(wallet.allowance(), wallet.allowance_source(), balances.balance(wallet.allowance())),
        },
        {wallet.winnings(), wallet.restricted(), wallet.live(), wallet.allowance()});
    }
    const Amount allowance    = balances.balance(wallet.allowance()) + frozenCap;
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
  return journalEntrySpec(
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
