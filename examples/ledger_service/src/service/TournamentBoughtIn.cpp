#include "logic/core/AsCents.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/RefusalWords.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OptionalTransfers.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

#include <algorithm>
#include <optional>
#include <string>

Receipt LedgerService::tournamentBoughtIn(const TournamentBoughtIn& request) noexcept
{
  return getReceiptOfPosting(planTournamentBoughtIn(request));
}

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
    if (balances.getStatus(waitlistAccount) != AccountStatus::Open)
    {
      return rejected("waitlist entry: already closed");
    }

    const Cents balance = balances.getBalance(waitlistAccount);
    if (balance < 0)
    {
      return rejected("waitlist entry: a negative balance");
    }

    const Cents buyInFromEntry = std::min(balance, buyIn);
    const Cents feeFromEntry   = std::min(asCents(balance - buyInFromEntry), fee);
    return moves({transferIfAny(waitlistAccount, poolAccount, buyInFromEntry),
                  transferIfAny(waitlistAccount, feeIncomeAccount, feeFromEntry),
                  transferIfAny(waitlistAccount, availableAccount, asCents(balance - buyInFromEntry - feeFromEntry)),
                  transferIfAny(availableAccount, poolAccount, asCents(buyIn - buyInFromEntry)),
                  transferIfAny(availableAccount, feeIncomeAccount, asCents(fee - feeFromEntry))});
  };
}

} // namespace

} // namespace ledger::operations::tournament

ledger::Result<ledger::JournalEntrySpec> LedgerService::planTournamentBoughtIn(const TournamentBoughtIn& request) noexcept
{
  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.buy_in());
  if (ledger::operations::getMoneyConfig(request.fee()) != moneyConfig)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(ledger::operations::notOneMoneyConfig());
  }

  const MoneyConfig chipsMoneyConfig = ledger::operations::getMoneyConfig(request.chips());
  const Account availableAccount     = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  const Account poolAccount          = ledger::operations::getTournamentPoolAccount(request.tournament_id(), moneyConfig);
  const Account feeIncomeAccount     = ledger::operations::getHouseFeeIncomeAccount(moneyConfig, request.player_id());

  const std::optional<TransferLine> chips =
    ledger::operations::other::transferIfAny(ledger::operations::getTournamentChipIssuerAccount(request.tournament_id(), chipsMoneyConfig),
                                             ledger::operations::getPlayerInPlayAccount(request.player_id(), chipsMoneyConfig, request.session_id()),
                                             request.chips().amount());

  const std::optional<ledger::ExternalRefId>& waitlistEntryId = request.waitlist_entry_id();
  if (!waitlistEntryId)
  {
    // Moving nothing at all is Invalid (the engine says so).
    return ledger::operations::getJournalEntrySpec({
      .operation_id      = ledger::LedgerOperation::TournamentBoughtIn,
      .operation_version = ledger::chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {ledger::operations::getCompetitionLink(request.tournament_id())},
      .transfers =
        ledger::operations::other::transfersThatMove({chips,
                                                      ledger::operations::other::transferIfAny(availableAccount, poolAccount, request.buy_in().amount()),
                                                      ledger::operations::other::transferIfAny(availableAccount, feeIncomeAccount, request.fee().amount())}),
    });
  }

  // From the waitlist entry, which closes.
  const ledger::Cents buyIn     = ledger::asCents(request.buy_in().amount());
  const ledger::Cents fee       = ledger::asCents(request.fee().amount());
  const Account waitlistAccount = ledger::operations::getPlayerInWaitlistAccount(request.player_id(), moneyConfig, *waitlistEntryId);
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::TournamentBoughtIn,
      .operation_version = ledger::chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {ledger::operations::getCompetitionLink(request.tournament_id())},
      .transfers         = ledger::operations::other::transfersThatMove({chips}),
      .reads             = {waitlistAccount, availableAccount, poolAccount, feeIncomeAccount},
      .planner_input     = buyIn.toString() + ";" + fee.toString(),
      .close_after       = {waitlistAccount},
    },
    ledger::operations::tournament::waitlistEntryPaysFirst(buyIn, fee, waitlistAccount, availableAccount, poolAccount, feeIncomeAccount));
}
