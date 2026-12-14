#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusWinHold.hpp"

#include "ledger/operations/casino/CasinoOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /casino/bonus/win/hold on the `admin` server - hold a poker or tournament win while a bonus is live.
// Holds: available → player_bonus_winnings(bonus).

namespace
{
Receipt postItem(const CasinoBonusWinHeld& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::casino::bonusWinHeld(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusWinHeld, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
