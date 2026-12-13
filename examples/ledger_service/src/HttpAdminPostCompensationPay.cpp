#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCompensationPay.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /compensation/pay on the `admin` server - compensation: the house makes good a problem it caused.
// Compensation: house_compensation_expense → available.

namespace
{
Receipt post(const CompensationPaid& body) noexcept
{
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::compensation::paid(
    ledger_service::meta(body.reason()), body.player_id().value(), ledger_service::fundsOf(*body.funds()), body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, CompensationPaid, items)
{
  return ledger_service::each<Result>(items, post);
}
