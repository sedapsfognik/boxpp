#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCurrencyConvert.hpp"

#include "ledger/templates/other/OtherTemplates.hpp"
#include "src/Ledger.hpp"

// POST /currency/convert on the `admin` server - convert a player's money between currencies.
// CurrencyConverted: available(from) → house_fx_position(from); house_fx_position(to) → available(to).

namespace
{
Receipt post(const CurrencyConverted& body) noexcept
{
  return ledger_service::answer(ledger::templates::currency::converted(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CurrencyConverted, items)
{
  return ledger_service::each<Result>(items, post);
}
