#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

namespace ledger::operations::compensation
{

Result<JournalEntrySpec> paid(const CompensationPaid& request) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account expenseAccount   = houseCompensationExpenseAccount(moneyConfig, request.player_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec({
    .operation_id      = LedgerOperation::CompensationPaid,
    .operation_version = chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {transfer(expenseAccount, availableAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::compensation
