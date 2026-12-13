#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositChargeBack.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/charge_back on the `admin` server: DepositChargedBack. The payer reversed a deposit:
// what the player still has goes back to the provider, the rest becomes the player's debt.

namespace
{
Receipt post(const DepositChargedBack& body) noexcept
{
  const ledger::templates::deposit::ChargebackArgs chargeback{
    .player          = body.player_id().value(),
    .funds           = ledger_service::fundsOf(*body.funds()),
    .provider        = ledger_service::providerRef(body.provider()),
    .transactionUuid = body.transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body.provider_tx_id()),
    .providerStatus  = body.provider_status().value(),
  };
  return ledger_service::answer(ledger::templates::deposit::chargedBack(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositChargedBack), chargeback));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositChargedBack, items)
{
  return ledger_service::each<Result>(items, post);
}
