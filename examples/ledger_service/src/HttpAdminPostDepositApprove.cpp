#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositApprove.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/approve on the `admin` server: DepositApproved. The provider approved a deposit; the
// money comes from the provider's clearing account to the player, repaying any debt first. The
// transaction plus state are the idempotency key, so a repeated webhook (or the same RabbitMQ event)
// is AlreadyPosted.

namespace
{
Receipt post(const DepositApproved& body) noexcept
{
  const ledger::templates::deposit::Args deposit{
    .player          = body.player_id().value(),
    .funds           = ledger_service::fundsOf(*body.funds()),
    .provider        = ledger_service::providerRef(body.provider()),
    .transactionUuid = body.transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body.provider_tx_id()),
  };
  return ledger_service::answer(ledger::templates::deposit::approved(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositApproveByPp), deposit));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositApproved, items)
{
  return ledger_service::each<Result>(items, post);
}
