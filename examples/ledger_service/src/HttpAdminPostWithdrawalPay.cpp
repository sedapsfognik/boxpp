#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalPay.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawal/pay on the `admin` server: WithdrawalPaid, the same model and posting as the
// RabbitMQ event. Pending → the provider; fee_to_house stays with the house.

namespace
{
Receipt post(const WithdrawalPaid& body) noexcept
{
  return ledger_service::answer(ledger::templates::withdrawal::paid(ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalApproveByPp), body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalPaid, items)
{
  return ledger_service::each<Result>(items, post);
}
