#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTransfers.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /transfers on the `admin` server: player to player, one entry with one transfer. The
// sender's available balance must cover it (422 otherwise); the caller's idempotency key makes a
// retried request safe.

// clang-format off
BOXPP_HTTP(LedgerService, Transfer, body)
// clang-format on
{
  return ledger_service::answer(
    [&]
    {
      return ledger_service::engine().post(ledger::templates::promo::p2pTransfer(ledger_service::meta(ledger_service::reason::Transfer),
                                                                                 body->from_player().value(),
                                                                                 body->to_player().value(),
                                                                                 ledger_service::unitOf(body->currency()),
                                                                                 body->amount().value(),
                                                                                 body->idempotency_key().value()));
    });
}
