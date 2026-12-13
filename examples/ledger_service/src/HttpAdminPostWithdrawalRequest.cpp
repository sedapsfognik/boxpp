#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalRequest.hpp"

#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /withdrawal/request on the `admin` server: WithdrawalRequested. Available → pending withdrawal.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

namespace
{
Receipt post(const WithdrawalRequested& body) noexcept
{
  return ledger_service::answer(ledger::templates::withdrawal::requested(body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalRequested, items)
{
  return Result::ok(ledger_service::each(items, post));
}
