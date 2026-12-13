#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalPay.hpp"

#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /withdrawal/pay on the `admin` server: WithdrawalPaid, the same model and posting as the
// RabbitMQ event. Pending → the provider; fee_to_house stays with the house.

namespace
{
Receipt post(const WithdrawalPaid& body) noexcept
{
  return ledger_service::answer(ledger::templates::withdrawal::paid(body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalPaid, items)
{
  return Result::ok(ledger_service::each(items, post));
}
