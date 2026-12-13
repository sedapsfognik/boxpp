#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRelease.hpp"

#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /deposit/release on the `admin` server: DepositReleased. PRM cleared a held deposit: the whole
// hold repays the player's debt first, the rest becomes available; the hold closes.

namespace
{
Receipt post(const DepositReleased& body) noexcept
{
  return ledger_service::answer(ledger::templates::deposit::released(body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositReleased, items)
{
  return Result::ok(ledger_service::each(items, post));
}
