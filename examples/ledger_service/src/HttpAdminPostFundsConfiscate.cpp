#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostFundsConfiscate.hpp"

#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /funds/confiscate on the `admin` server: FundsConfiscated. Money taken from a player for good,
// from available, pending withdrawal or a withheld withdrawal (named by its transaction). Actor and
// comment are required.

namespace
{
Receipt post(const FundsConfiscated& body) noexcept
{
  return ledger_service::answer(ledger::templates::funds::confiscated(body));
}
} // namespace

BOXPP_HTTP(LedgerService, FundsConfiscated, items)
{
  return Result::ok(ledger_service::each(items, post));
}
