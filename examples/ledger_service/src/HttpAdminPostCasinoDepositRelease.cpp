#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositRelease.hpp"

#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /casino/deposit/release on the `admin` server - release a deposit reservation no bonus took.
// CasinoDepositReleased: player_bonus_deposit(deposit) → available, closed.

namespace
{
Receipt postItem(const CasinoDepositReleased& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::templates::casino::depositReleased(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoDepositReleased, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
