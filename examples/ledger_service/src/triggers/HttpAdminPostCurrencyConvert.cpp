#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCurrencyConvert.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /currency/convert on the `admin` server - convert a player's money between currencies.
// CurrencyConverted: available(from) → house_fx_position(from); house_fx_position(to) → available(to).

BOXPP_HTTP(LedgerService, LedgerService& service, CurrencyConverted items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::currencyConverted));
}
