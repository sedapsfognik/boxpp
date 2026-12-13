#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedTopUp.hpp"

#include "ledger/templates/other/OtherTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /managed/top_up on the `admin` server - top up a house-managed player.
// ManagedPlayerTopUp: house_managed_float → available.

namespace
{
Receipt post(const ManagedToppedUp& body) noexcept
{
  return ledger_service::answer(ledger::templates::managed::toppedUp(body));
}
} // namespace

BOXPP_HTTP(LedgerService, ManagedToppedUp, items)
{
  return Result::ok(ledger_service::each(items, post));
}
