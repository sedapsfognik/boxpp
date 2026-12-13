#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRefund.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/refund on the `admin` server: DepositRefunded. PRM refunded a held deposit to the
// payer: the whole hold goes back to the provider; the hold closes. The body says why (80-82).

namespace
{
Receipt post(const DepositRefunded& body) noexcept
{
  return ledger_service::answer(ledger::templates::deposit::refunded(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositRefunded, items)
{
  return ledger_service::each<Result>(items, post);
}
