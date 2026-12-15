#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/poker/PokerOperations.hpp"

#include <optional>
#include <vector>

namespace ledger::operations::poker
{

Result<JournalEntrySpec> rakebackPaid(const PokerRakebackPaid& request) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<ExternalRefId>& tableId = request.table_id();
  const Account expenseAccount                = houseRakebackExpenseAccount(moneyConfig, request.player_id());
  const Account toAccount =
    tableId ? playerInPlayAccount(request.player_id(), moneyConfig, *tableId) : playerAvailableAccount(request.player_id(), moneyConfig);
  const std::vector<JournalEntryLink> links = tableId ? std::vector<JournalEntryLink>{gameSessionLink(*tableId)} : std::vector<JournalEntryLink>{};
  return journalEntrySpec({
    .operation_id      = LedgerOperation::PokerRakebackPaid,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::Rakeback,
    .idempotency_key   = request.idempotency_key(),
    .links             = links,
    .transfers         = {transfer(expenseAccount, toAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::poker
