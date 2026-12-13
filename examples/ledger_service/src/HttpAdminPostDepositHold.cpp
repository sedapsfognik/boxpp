#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositHold.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/hold on the `admin` server: DepositHeld. The deposit waits in the player's deposit
// hold for PRM review.

namespace
{
Receipt post(const DepositHeld& body) noexcept
{
  const ledger::templates::deposit::Args deposit{
    .player          = body.player_id().value(),
    .funds           = ledger_service::fundsOf(*body.funds()),
    .provider        = ledger_service::providerRef(body.provider()),
    .transactionUuid = body.transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body.provider_tx_id()),
    .state           = "deposit_held",
  };
  return ledger_service::answer(ledger::templates::deposit::held(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositHeld), deposit));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositHeld, items)
{
  return ledger_service::each<Result>(items, post);
}
