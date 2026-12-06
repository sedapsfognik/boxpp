#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostFxConversions.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /fx/conversions on the `admin` server - convert a player's money between currencies.
// CurrencyConversion: available(from) → fx_position(from); fx_position(to) → available(to).

BOXPP_HTTP(LedgerService, FxConversion, body)
{
  const ledger::templates::Meta meta{
    .service      = ledger_service::kServiceName,
    .reason       = ledger_api::UpdateBalanceReason::CurrencyConversion,
    .metadataJson = ledger_service::jsonObject({{"rate", body->rate()}}),
  };
  const ledger::templates::fx::ConvertArgs conversion{
    .player         = body->player().value(),
    .from           = ledger_service::fundsOf(*body->from()),
    .to             = ledger_service::fundsOf(*body->to()),
    .idempotencyKey = body->idempotency_key().value(),
  };
  return ledger_service::answer(ledger::templates::fx::convert(meta, conversion));
}
