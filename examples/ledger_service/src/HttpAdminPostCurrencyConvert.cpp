#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCurrencyConvert.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /currency/convert on the `admin` server - convert a player's money between currencies.
// CurrencyConverted: available(from) → house_fx_position(from); house_fx_position(to) → available(to).

namespace
{
Receipt post(const CurrencyConverted& body) noexcept
{
  const ledger::templates::Meta meta{
    .service      = ledger_service::kServiceName,
    .reason       = ledger_api::UpdateBalanceReason::CurrencyConverted,
    .metadataJson = ledger_service::jsonObject({{"rate", body.rate()}}),
  };
  const ledger::templates::currency::ConvertArgs conversion{
    .player         = body.player_id().value(),
    .from           = ledger_service::fundsOf(*body.from()),
    .to             = ledger_service::fundsOf(*body.to()),
    .idempotencyKey = body.idempotency_key().value(),
  };
  return ledger_service::answer(ledger::templates::currency::converted(meta, conversion));
}
} // namespace

BOXPP_HTTP(LedgerService, CurrencyConverted, items)
{
  return ledger_service::each<Result>(items, post);
}
