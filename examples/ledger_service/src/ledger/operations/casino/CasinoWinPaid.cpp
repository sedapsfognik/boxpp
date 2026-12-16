#include "CasinoWinPaidValidator.hpp"
#include "ledger/core/AsCents.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"
#include "ledger/operations/casino/CasinoRounds.hpp"
#include "ledger/operations/casino/CasinoWallets.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"

#include <algorithm>
#include <optional>
#include <string>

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

Result<JournalEntrySpec> winPaid(const CasinoWinPaid& request) noexcept
{
  const CasinoRound round = CasinoWinPaidValidator::toCasinoRound(request);
  if (const std::optional<ExternalRefId>& bonusId = round.bonus_id())
  {
    return bonusWin(round, request.funds(), *bonusId);
  }

  return plainWin(round, request.funds());
}

} // namespace ledger::operations::casino
