#include "ledger/core/AsCents.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/RefusalWords.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OptionalTransfers.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace ledger::operations::tournament
{

namespace
{

// The planner of a buy-in paid from a waitlist entry: the entry pays the buy-in, then the fee;
// available covers what it lacks and gets what it holds beyond them.
Planner waitlistEntryPaysFirst(const Cents& buyIn,
                               const Cents& fee,
                               const Account& waitlistAccount,
                               const Account& availableAccount,
                               const Account& poolAccount,
                               const Account& feeIncomeAccount) noexcept
{
  return [buyIn, fee, waitlistAccount, availableAccount, poolAccount, feeIncomeAccount](const BalanceView& balances) noexcept
  {
    if (balances.status(waitlistAccount) != AccountStatus::Open)
    {
      return rejected("waitlist entry: already closed");
    }

    const Cents held = balances.balance(waitlistAccount);
    if (held < 0)
    {
      return rejected("waitlist entry: a negative balance");
    }

    const Cents buyInFromEntry = std::min(held, buyIn);
    const Cents feeFromEntry   = std::min(asCents(held - buyInFromEntry), fee);
    return moves({transferIfAny(waitlistAccount, poolAccount, buyInFromEntry),
                  transferIfAny(waitlistAccount, feeIncomeAccount, feeFromEntry),
                  transferIfAny(waitlistAccount, availableAccount, asCents(held - buyInFromEntry - feeFromEntry)),
                  transferIfAny(availableAccount, poolAccount, asCents(buyIn - buyInFromEntry)),
                  transferIfAny(availableAccount, feeIncomeAccount, asCents(fee - feeFromEntry))});
  };
}

} // namespace

Result<JournalEntrySpec> boughtIn(const TournamentBoughtIn& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.buy_in());
  if (moneyConfigOf(request.fee()) != moneyConfig)
  {
    return Result<JournalEntrySpec>::fail(notOneMoneyConfig());
  }

  const MoneyConfig chipsMoneyConfig                  = moneyConfigOf(request.chips());
  const Account availableAccount                      = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account poolAccount                           = tournamentPoolAccount(request.tournament_id(), moneyConfig);
  const Account feeIncomeAccount                      = houseFeeIncomeAccount(moneyConfig, request.player_id());
  const std::optional<TransferLine> chips             = other::transferIfAny(tournamentChipIssuerAccount(request.tournament_id(), chipsMoneyConfig),
                                                                 playerInPlayAccount(request.player_id(), chipsMoneyConfig, request.session_id()),
                                                                 request.chips().amount());
  const std::optional<ExternalRefId>& waitlistEntryId = request.waitlist_entry_id();
  if (!waitlistEntryId)
  {
    // Moving nothing at all is Invalid (the engine says so).
    return journalEntrySpec({
      .operation_id      = LedgerOperation::TournamentBoughtIn,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {competitionLink(request.tournament_id())},
      .transfers         = other::transfersThatMove({chips,
                                                     other::transferIfAny(availableAccount, poolAccount, request.buy_in().amount()),
                                                     other::transferIfAny(availableAccount, feeIncomeAccount, request.fee().amount())}),
    });
  }

  // From the waitlist entry, which closes.
  const Cents buyIn             = asCents(request.buy_in().amount());
  const Cents fee               = asCents(request.fee().amount());
  const Account waitlistAccount = playerInWaitlistAccount(request.player_id(), moneyConfig, *waitlistEntryId);
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::TournamentBoughtIn,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {competitionLink(request.tournament_id())},
      .transfers         = other::transfersThatMove({chips}),
      .reads             = {waitlistAccount, availableAccount, poolAccount, feeIncomeAccount},
      .planner_input     = buyIn.toString() + ";" + fee.toString(),
      .close_after       = {waitlistAccount},
    },
    waitlistEntryPaysFirst(buyIn, fee, waitlistAccount, availableAccount, poolAccount, feeIncomeAccount));
}

} // namespace ledger::operations::tournament
