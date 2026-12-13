#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositApprove.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/approve on the `admin` server: DepositApproved. The provider approved a deposit; the
// money comes from the provider's clearing account to the player, repaying any debt first. The
// transaction plus state are the idempotency key, so a repeated webhook (or the same RabbitMQ event)
// is AlreadyPosted.

namespace
{
Receipt post(const DepositApproved& body) noexcept
{
  return ledger_service::answer(ledger::templates::deposit::approved(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositApproveByPp), body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositApproved, items)
{
  return ledger_service::each<Result>(items, post);
}
