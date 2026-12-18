#include "logic/core/AsCents.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/RefusalWords.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/casino/CasinoWallets.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "service/LedgerService.hpp"

#include <algorithm>
#include <optional>
#include <string>

Receipt LedgerService::casinoBonusSettled(const CasinoBonusSettled& request) noexcept
{
  return getReceiptOfPosting(planCasinoBonusSettled(request));
}

namespace ledger::operations::casino
{

namespace
{

// A settle of a bonus that already completed (late wins, refunds): the bonus balance, from the
// campaign's expense, within what is left of the allowance.
Plan payWithinAllowance(
  const BalanceView& balances, const CasinoWallet& wallet, const Cents& bonusBalance, const Account& availableAccount, const Account& expenseAccount) noexcept
{
  const Cents paid = std::min(bonusBalance, balances.getBalance(wallet.allowance()));
  return moves({transferIfAny(expenseAccount, availableAccount, paid), transferIfAny(wallet.allowance(), wallet.allowanceSource(), paid)});
}

// Cancelling a live bonus: the principal unlocked, the bonus no longer live, the winnings forfeited,
// the allowance closed.
Plan cancelLiveBonus(const BalanceView& balances, const CasinoWallet& wallet, const Account& availableAccount, const Account& forfeitAccount) noexcept
{
  return moves(
    {
      transferIfAny(wallet.restricted(), availableAccount, balances.getBalance(wallet.restricted())),
      transferIfAny(wallet.live(), wallet.slotSource(), asCents(1)),
      transferIfAny(wallet.slot(), wallet.slotSource(), asCents(1)),
      transferIfAny(wallet.winnings(), forfeitAccount, balances.getBalance(wallet.winnings())),
      transferIfAny(wallet.allowance(), wallet.allowanceSource(), balances.getBalance(wallet.allowance())),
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
  const Cents balance      = balances.getBalance(wallet.winnings());
  const Cents principal    = balances.getBalance(wallet.restricted());
  const Cents allowance    = asCents(balances.getBalance(wallet.allowance()) + frozenCap);
  const Cents released     = std::min(asCents(balance + bonusBalance), allowance);
  const Cents realReleased = std::min(balance, released);
  const Cents bonusCredit  = asCents(released - realReleased);
  return moves(
    {
      transferIfAny(wallet.restricted(), availableAccount, principal),
      transferIfAny(wallet.live(), wallet.slotSource(), asCents(1)),
      transferIfAny(wallet.slot(), wallet.slotSource(), asCents(1)),
      transferIfAny(wallet.allowanceSource(), wallet.allowance(), frozenCap),
      transferIfAny(wallet.winnings(), availableAccount, realReleased),
      transferIfAny(wallet.winnings(), forfeitAccount, asCents(balance - realReleased)),
      transferIfAny(expenseAccount, availableAccount, bonusCredit),
      transferIfAny(wallet.allowance(), wallet.allowanceSource(), released),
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
    const CasinoBonusState bonusState = getBonusState(balances, wallet);
    if (bonusState == CasinoBonusState::NotActive)
    {
      return rejected("the bonus is not active");
    }

    if (bonusState == CasinoBonusState::Cancelled || (bonusState == CasinoBonusState::Completed && !completed))
    {
      return planned({}); // a late settle of a cancelled bonus pays nothing
    }

    if (bonusState == CasinoBonusState::Completed)
    {
      return payWithinAllowance(balances, wallet, bonusBalance, availableAccount, expenseAccount);
    }

    // Live: this settle ends it.
    return completed ? completeLiveBonus(balances, wallet, bonusBalance, frozenCap, availableAccount, forfeitAccount, expenseAccount)
                     : cancelLiveBonus(balances, wallet, availableAccount, forfeitAccount);
  };
}

} // namespace

} // namespace ledger::operations::casino

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCasinoBonusSettled(const CasinoBonusSettled& request) noexcept
{
  const MoneyConfig moneyConfig          = ledger::operations::getMoneyConfig(request.bonusBalance()); // the casino's bonus balance being settled
  const std::optional<Funds>& cashoutCap = request.cashoutCap();                                       // freespin mode: the cap, frozen now
  if (!ledger::operations::inMoneyConfig(cashoutCap, moneyConfig))
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(ledger::operations::notInBonusMoneyConfig());
  }

  const ledger::Result<ledger::IdempotencyKey> key =
    ledger::asResult(ledger::IdempotencyKey::create("wallet:" + request.bonusId().value() + ":settle:" + request.settlementId().value()));

  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const bool completed             = request.completed();
  const ledger::Cents bonusBalance = ledger::asCents(request.bonusBalance().amount());
  const CasinoWallet wallet        = ledger::operations::casino::getWallet(request.playerId(), moneyConfig, request.bonusId());
  const Account availableAccount   = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);
  const Account forfeitAccount     = ledger::operations::getHouseBonusForfeitAccount(moneyConfig, request.playerId());
  // house_bonus_expense(campaign) pays the bonus money that becomes real.
  const Account expenseAccount  = ledger::operations::getHouseBonusExpenseAccount(moneyConfig, request.campaignId());
  const ledger::Cents frozenCap = cashoutCap ? ledger::asCents(cashoutCap->amount()) : ledger::asCents(0);
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::CasinoBonusSettled,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = completed ? ledger::UpdateBalanceReason::CasinoBonusCompleted : ledger::UpdateBalanceReason::CasinoBonusForfeiture,
      .idempotencyKey   = *key.value,
      .links            = {ledger::operations::getBonusLink(request.bonusId()), ledger::operations::getCampaignLink(request.campaignId())},
      .reads            = ledger::operations::casino::getWalletReads(wallet, {availableAccount, forfeitAccount, expenseAccount}),
      .plannerInput     = bonusBalance.toString() + ";" + (completed ? "completed" : "cancelled") + ";" + (cashoutCap ? cashoutCap->amount().toString() : ""),
    },
    ledger::operations::casino::settleOnLockedBalances(completed, frozenCap, bonusBalance, wallet, availableAccount, forfeitAccount, expenseAccount));
}
