#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRelease.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/release on the `admin` server: DepositReleased. PRM cleared a held deposit: the whole
// hold repays the player's debt first, the rest becomes available; the hold closes.

namespace
{
Receipt post(const DepositReleased& body) noexcept
{
  const ledger::templates::deposit::Args deposit{
    .player = body.player_id().value(),
    .funds =
      {
        .unit   = ledger_service::unitOf(*body.money_config()),
        .amount = 0,
      },
    .provider        = ledger_service::providerRef(body.provider()),
    .transactionUuid = body.transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body.provider_tx_id()),
    .state           = "deposit_released",
  };
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::deposit::released(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositReleased), deposit)));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositReleased, items)
{
  return ledger_service::each<Result>(items, post);
}
