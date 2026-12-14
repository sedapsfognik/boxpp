#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDebtWriteOff.hpp"

#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /debt/write_off on the `admin` server: DebtWrittenOff. The house forgives the player's whole
// debt in the money type and currency. Actor and comment are required.

namespace
{
Receipt postItem(const DebtWrittenOff& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::templates::debt::writtenOff(body));
}
} // namespace

BOXPP_HTTP(LedgerService, DebtWrittenOff, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
