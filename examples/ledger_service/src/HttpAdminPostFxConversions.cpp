#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostFxConversions.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /fx/conversions on the `admin` server - convert a player's money between currencies.
// CurrencyConversion: available(from) → fx_position(from); fx_position(to) → available(to).

// clang-format off
BOXPP_HTTP(LedgerService, FxConversion, body)
// clang-format on
{
  auto meta         = ledger_service::meta(ledger_api::UpdateBalanceReason::CurrencyConversion);
  meta.metadataJson = ledger_service::jsonObject({ { "rate", body->rate() } });
  const ledger::templates::fx::ConvertArgs conversion{ .player         = body->player().value(),
                                                       .from           = ledger_service::unitOf(body->from_currency()),
                                                       .fromAmount     = body->from_amount().value(),
                                                       .to             = ledger_service::unitOf(body->to_currency()),
                                                       .toAmount       = body->to_amount().value(),
                                                       .idempotencyKey = body->idempotency_key().value() };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::fx::convert(meta, conversion)));
}
