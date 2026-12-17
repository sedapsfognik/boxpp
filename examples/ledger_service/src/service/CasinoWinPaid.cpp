#include "CasinoWinPaidValidator.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/casino/CasinoRounds.hpp"
#include "logic/operations/casino/CasinoWallets.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "service/LedgerService.hpp"

#include <algorithm>
#include <optional>
#include <string>

Receipt LedgerService::casinoWinPaid(const CasinoWinPaid& request) noexcept
{
  return receiptOfPosting(planCasinoWinPaid(request));
}

namespace ledger::operations::casino
{

namespace
{

// The planner of a win on a bonus: held while it is live, paid within the allowance after a
// completion (the rest forfeited), forfeited after a cancel.
Planner winIntoBonusWallet(
  const Cents& amount, const CasinoWallet& wallet, const Account& availableAccount, const Account& clearingAccount, const Account& forfeitAccount) noexcept
{
  return [amount, wallet, availableAccount, clearingAccount, forfeitAccount](const BalanceView& balances) noexcept
  {
    switch (bonusStateOf(balances, wallet))
    {
      case CasinoBonusState::Active:
        return moves({transferIfAny(clearingAccount, wallet.winnings(), amount)});
      case CasinoBonusState::Completed:
      {
        const Cents paid = std::min(amount, balances.balance(wallet.allowance()));
        return moves({transferIfAny(clearingAccount, availableAccount, paid),
                      transferIfAny(wallet.allowance(), wallet.allowance_source(), paid),
                      transferIfAny(clearingAccount, forfeitAccount, asCents(amount - paid))});
      }
      case CasinoBonusState::Cancelled:
        return moves({transferIfAny(clearingAccount, forfeitAccount, amount)});
      default:
        return rejected("the bonus is not active");
    }
  };
}

// The planner of a lost round: nothing moves.
Plan nothingToMove(const BalanceView&) noexcept
{
  return planned({});
}

// A win on a bonus.
Result<JournalEntrySpec> bonusWin(const CasinoRound& round, const FundsOrZero& funds, const ExternalRefId& bonusId) noexcept
{
  const Result<IdempotencyKey> key = roundKey(round);
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig moneyConfig  = moneyConfigOf(funds);
  const CasinoWallet wallet      = walletOf(round.player_id(), moneyConfig, bonusId);
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig, round.round_id());
  const Account forfeitAccount   = houseBonusForfeitAccount(moneyConfig, round.player_id());
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::CasinoWinPaid,
      .operation_version = chart::version1(),
      .reason_id         = round.reason_id(),
      .idempotency_key   = *key.value,
      .links             = roundLinks(round),
      .reads             = walletReads(wallet, {availableAccount, clearingAccount, forfeitAccount}),
      .planner_input     = funds.amount().toString(),
    },
    winIntoBonusWallet(asCents(funds.amount()), wallet, availableAccount, clearingAccount, forfeitAccount));
}

// A win without a bonus: the aggregator → available; a win of 0 posts nothing (NothingToPost).
Result<JournalEntrySpec> plainWin(const CasinoRound& round, const FundsOrZero& funds) noexcept
{
  const Result<IdempotencyKey> key = roundKey(round);
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig moneyConfig  = moneyConfigOf(funds);
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig, round.round_id());
  if (funds.amount() == 0)
  {
    // A lost round: accepted, nothing moves.
    return journalEntrySpec(
      {
        .operation_id      = LedgerOperation::CasinoWinPaid,
        .operation_version = chart::version1(),
        .reason_id         = round.reason_id(),
        .idempotency_key   = *key.value,
        .links             = roundLinks(round),
        .reads             = {availableAccount},
        .planner_input     = "zero",
      },
      nothingToMove);
  }

  const Result<TransferLine> win = transfer(clearingAccount, availableAccount, asCents(funds.amount()));
  if (!win.value)
  {
    return Result<JournalEntrySpec>::fail(win.error);
  }

  return journalEntrySpec({
    .operation_id      = LedgerOperation::CasinoWinPaid,
    .operation_version = chart::version1(),
    .reason_id         = round.reason_id(),
    .idempotency_key   = *key.value,
    .links             = roundLinks(round),
    .transfers         = {*win.value},
  });
}

} // namespace

} // namespace ledger::operations::casino

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCasinoWinPaid(const CasinoWinPaid& request) noexcept
{
  const CasinoRound round = CasinoWinPaidValidator::toCasinoRound(request);
  if (const std::optional<ledger::ExternalRefId>& bonusId = round.bonus_id())
  {
    return ledger::operations::casino::bonusWin(round, request.funds(), *bonusId);
  }

  return ledger::operations::casino::plainWin(round, request.funds());
}
