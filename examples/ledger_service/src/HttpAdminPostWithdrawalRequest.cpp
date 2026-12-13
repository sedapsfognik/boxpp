#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalRequest.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawal/request on the `admin` server: WithdrawalRequested. Available → pending withdrawal.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

namespace
{
Receipt post(const WithdrawalRequested& body) noexcept
{
  return ledger_service::answer(
    ledger::templates::withdrawal::requested(ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalRequestByPlayer), body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalRequested, items)
{
  return ledger_service::each<Result>(items, post);
}
