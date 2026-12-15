#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPromoCredit.hpp"

#include "glue/Batch.hpp"
#include "glue/Receipts.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

// POST /promo/credit on the `admin` server - a promotional credit: the campaign's expense → the player.
// Every promotional credit: house_bonus_expense(campaign) → available or player_in_play(table).

namespace
{
Receipt postItem(const PromoCredited& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::promo::credited(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PromoCredited, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
