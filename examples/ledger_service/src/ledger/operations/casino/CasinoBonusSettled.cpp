#include "ledger/core/AsCents.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/RefusalWords.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"
#include "ledger/operations/casino/CasinoWallets.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace ledger::operations::casino
{

namespace
{

// A settle of a bonus that already completed (late wins, refunds): the bonus balance, from the
// campaign's expense, within what is left of the allowance.
Plan payWithinAllowance(
  const BalanceView& balances, const CasinoWallet& wallet, const Cents& bonusBalance, const Account& availableAccount, const Account& expenseAccount) noexcept
{
  const Cents paid = std::min(bonusBalance, balances.balance(wallet.allowance()));
  return moves({transferIfAny(expenseAccount, availableAccount, paid), transferIfAny(wallet.allowance(), wallet.allowance_source(), paid)});
}

// Cancelling a live bonus: the principal unlocked, the bonus no longer live, the winnings forfeited,
// the allowance closed.
Plan cancelLiveBonus(const BalanceView& balances, const CasinoWallet& wallet, const Account& availableAccount, const Account& forfeitAccount) noexcept
{
  return moves(
    {
      transferIfAny(wallet.restricted(), availableAccount, balances.balance(wallet.restricted())),
      transferIfAny(wallet.live(), wallet.slot_source(), asCents(1)),
      transferIfAny(wallet.slot(), wallet.slot_source(), asCents(1)),
      transferIfAny(wallet.winnings(), forfeitAccount, balances.balance(wallet.winnings())),
      transferIfAny(wallet.allowance(), wallet.allowance_source(), balances.balance(wallet.allowance())),
    },
    {wallet.winnings(), wallet.restricted(), wallet.live(), wallet.allowance()});
}

// Completing a live bonus: the principal unlocked, the bonus no longer live; released =
// min(winnings + bonus, allowance with `frozenCap`), held winnings first, then bonus money from the
// campaign's expense; the rest of the winnings forfeited.
Plan completeLiveBonus(const BalanceView& balances,
                       const CasinoWallet& wallet,
                       const Cents& bonusBalance,
                       const Cents& frozenCap,
                       const Account& availableAccount,
                       const Account& forfeitAccount,
                       const Account& expenseAccount) noexcept
{
  const Cents held         = balances.balance(wallet.winnings());
  const Cents principal    = balances.balance(wallet.restricted());
  const Cents allowance    = asCents(balances.balance(wallet.allowance()) + frozenCap);
  const Cents released     = std::min(asCents(held + bonusBalance), allowance);
  const Cents realReleased = std::min(held, released);
  const Cents bonusCredit  = asCents(released - realReleased);
  return moves(
    {
      transferIfAny(wallet.restricted(), availableAccount, principal),
      transferIfAny(wallet.live(), wallet.slot_source(), asCents(1)),
      transferIfAny(wallet.slot(), wallet.slot_source(), asCents(1)),
      transferIfAny(wallet.allowance_source(), wallet.allowance(), frozenCap),
      transferIfAny(wallet.winnings(), availableAccount, realReleased),
      transferIfAny(wallet.winnings(), forfeitAccount, asCents(held - realReleased)),
      transferIfAny(expenseAccount, availableAccount, bonusCredit),
      transferIfAny(wallet.allowance(), wallet.allowance_source(), released),
    },
    {wallet.winnings(), wallet.restricted(), wallet.live()});
}

// The planner of a settle, by the bonus's state on the locked balances: a live bonus ends
// (`completed` or cancelled), a completed one pays within its allowance, a cancelled one nothing.
Planner settleOnLockedBalances(const bool completed,
                               const Cents& frozenCap,
                               const Cents& bonusBalance,
                               const CasinoWallet& wallet,
                               const Account& availableAccount,
                               const Account& forfeitAccount,
                               const Account& expenseAccount) noexcept
{
  return [completed, frozenCap, bonusBalance, wallet, availableAccount, forfeitAccount, expenseAccount](const BalanceView& balances) noexcept
  {
    const CasinoBonusState state = bonusStateOf(balances, wallet);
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
      return payWithinAllowance(balances, wallet, bonusBalance, availableAccount, expenseAccount);
    }

    // Live: this settle ends it.
    return completed ? completeLiveBonus(balances, wallet, bonusBalance, frozenCap, availableAccount, forfeitAccount, expenseAccount)
                     : cancelLiveBonus(balances, wallet, availableAccount, forfeitAccount);
  };
}

} // namespace

Result<JournalEntrySpec> bonusSettled(const CasinoBonusSettled& request) noexcept
{
  const MoneyConfig moneyConfig   = moneyConfigOf(request.bonus_balance()); // the casino's bonus balance being settled
  const std::optional<Funds>& cap = request.cashout_cap();                  // freespin mode: the cap, frozen now
  if (!inMoneyConfig(cap, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail(notInBonusMoneyConfig());
  }

  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("wallet:" + request.bonus_id().value() + ":settle:" + request.settlement_id().value()));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }

  const bool completed           = request.completed();
  const Cents bonusBalance       = asCents(request.bonus_balance().amount());
  const CasinoWallet wallet      = walletOf(request.player_id(), moneyConfig, request.bonus_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account forfeitAccount   = houseBonusForfeitAccount(moneyConfig, request.player_id());
  // house_bonus_expense(campaign) pays the bonus money that becomes real.
  const Account expenseAccount = houseBonusExpenseAccount(moneyConfig, request.campaign_id());
  const Cents frozenCap        = cap ? asCents(cap->amount()) : asCents(0);
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::CasinoBonusSettled,
      .operation_version = chart::version1(),
      .reason_id         = completed ? UpdateBalanceReason::CasinoBonusCompleted : UpdateBalanceReason::CasinoBonusForfeiture,
      .idempotency_key   = *key.value,
      .links             = {bonusLink(request.bonus_id()), campaignLink(request.campaign_id())},
      .reads             = walletReads(wallet, {availableAccount, forfeitAccount, expenseAccount}),
      .planner_input     = bonusBalance.toString() + ";" + (completed ? "completed" : "cancelled") + ";" + (cap ? cap->amount().toString() : ""),
    },
    settleOnLockedBalances(completed, frozenCap, bonusBalance, wallet, availableAccount, forfeitAccount, expenseAccount));
}

} // namespace ledger::operations::casino
