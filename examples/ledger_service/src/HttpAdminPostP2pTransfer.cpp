#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostP2pTransfer.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /p2p/transfer on the `admin` server: player to player, one entry with one transfer. The
// sender's available balance must cover it (422 otherwise); the caller's idempotency key makes a
// retried request safe.

namespace
{
Receipt post(const P2pTransferred& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::p2p::transferred(ledger_service::meta(ledger_api::UpdateBalanceReason::TransferMoneyP2P),
                                                                      body.from_player_id().value(),
                                                                      body.to_player_id().value(),
                                                                      ledger_service::fundsOf(*body.funds()),
                                                                      body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, P2pTransferred, items)
{
  return ledger_service::each<Result>(items, post);
}
