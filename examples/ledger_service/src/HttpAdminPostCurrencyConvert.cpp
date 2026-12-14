#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCurrencyConvert.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /currency/convert on the `admin` server - convert a player's money between currencies.
// CurrencyConverted: available(from) → house_fx_position(from); house_fx_position(to) → available(to).

namespace
{
Receipt postItem(const CurrencyConverted& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::currency::converted(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CurrencyConverted, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
