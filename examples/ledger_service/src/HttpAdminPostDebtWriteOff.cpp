#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDebtWriteOff.hpp"

#include "glue/Batch.hpp"
#include "glue/Receipts.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"

// POST /debt/write_off on the `admin` server: DebtWrittenOff. The house forgives the player's whole
// debt in the money type and currency. Actor and comment are required.

namespace
{
Receipt postItem(const DebtWrittenOff& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::debt::writtenOff(body));
}
} // namespace

BOXPP_HTTP(LedgerService, DebtWrittenOff, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
