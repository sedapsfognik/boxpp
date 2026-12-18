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
  return getReceiptOfPosting(planCasinoWinPaid(request));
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
    switch (getBonusState(balances, wallet))
    {
      case CasinoBonusState::Active:
        return moves({transferIfAny(clearingAccount, wallet.winnings(), amount)});
      case CasinoBonusState::Completed:
      {
        const Cents paid = std::min(amount, balances.getBalance(wallet.allowance()));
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
Result<JournalEntrySpec> getBonusWin(const CasinoRound& round, const FundsOrZero& funds, const ExternalRefId& bonusId) noexcept
{
  const Result<IdempotencyKey> roundKey = getRoundKey(round);
  if (!roundKey.value)
  {
    return Result<JournalEntrySpec>::fail(roundKey.error);
  }

  const MoneyConfig moneyConfig                 = getMoneyConfig(funds);
  const CasinoWallet wallet                     = getWallet(round.player_id(), moneyConfig, bonusId);
  const Account playerAvailableAccount          = getPlayerAvailableAccount(round.player_id(), moneyConfig);
  const Account casinoAggregatorClearingAccount = getCasinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig, round.round_id());
  const Account houseBonusForfeitAccount        = getHouseBonusForfeitAccount(moneyConfig, round.player_id());
  return getJournalEntrySpec(
    {
      .operation_id      = LedgerOperation::CasinoWinPaid,
      .operation_version = chart::version1(),
      .reason_id         = round.reason_id(),
      .idempotency_key   = *roundKey.value,
      .links             = getRoundLinks(round),
      .reads             = getWalletReads(wallet, {playerAvailableAccount, casinoAggregatorClearingAccount, houseBonusForfeitAccount}),
      .planner_input     = funds.amount().toString(),
    },
    winIntoBonusWallet(asCents(funds.amount()), wallet, playerAvailableAccount, casinoAggregatorClearingAccount, houseBonusForfeitAccount));
}

// A win without a bonus: the aggregator → available; a win of 0 posts nothing (NothingToPost).
Result<JournalEntrySpec> plainWin(const CasinoRound& round, const FundsOrZero& funds) noexcept
{
  const Result<IdempotencyKey> roundKey = getRoundKey(round);
  if (!roundKey.value)
  {
    return Result<JournalEntrySpec>::fail(roundKey.error);
  }

  const MoneyConfig moneyConfig                 = getMoneyConfig(funds);
  const Account playerAvailableAccount          = getPlayerAvailableAccount(round.player_id(), moneyConfig);
  const Account casinoAggregatorClearingAccount = getCasinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig, round.round_id());
  if (funds.amount() == 0)
  {
    // A lost round: accepted, nothing moves.
    return getJournalEntrySpec(
      {
        .operation_id      = LedgerOperation::CasinoWinPaid,
        .operation_version = chart::version1(),
        .reason_id         = round.reason_id(),
        .idempotency_key   = *roundKey.value,
        .links             = getRoundLinks(round),
        .reads             = {playerAvailableAccount},
        .planner_input     = "zero",
      },
      nothingToMove);
  }

  const Result<TransferLine> win = transfer(casinoAggregatorClearingAccount, playerAvailableAccount, asCents(funds.amount()));
  if (!win.value)
  {
    return Result<JournalEntrySpec>::fail(win.error);
  }

  return getJournalEntrySpec({
    .operation_id      = LedgerOperation::CasinoWinPaid,
    .operation_version = chart::version1(),
    .reason_id         = round.reason_id(),
    .idempotency_key   = *roundKey.value,
    .links             = getRoundLinks(round),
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
    return ledger::operations::casino::getBonusWin(round, request.funds(), *bonusId);
  }

  return ledger::operations::casino::plainWin(round, request.funds());
}
