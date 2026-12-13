#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedFlush.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /managed/flush on the `admin` server - take all of a house-managed player's money back.
// ManagedPlayerFlushBalance: all of available → house_managed_float.

namespace
{
Receipt post(const ManagedFlushed& body) noexcept
{
  return ledger_service::answer(ledger::templates::managed::flushed(ledger_service::meta(ledger_api::UpdateBalanceReason::ManagedPlayerFlushBalance), body));
}
} // namespace

BOXPP_HTTP(LedgerService, ManagedFlushed, items)
{
  return ledger_service::each<Result>(items, post);
}
