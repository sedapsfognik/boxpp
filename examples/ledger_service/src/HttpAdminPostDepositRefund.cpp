#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRefund.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/refund on the `admin` server: DepositRefunded. PRM refunded a held deposit to the
// payer: the whole hold goes back to the provider; the hold closes. The body says why (80-82).

namespace
{
Receipt post(const DepositRefunded& body) noexcept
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
    .state           = "deposit_refunded",
  };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::deposit::refunded(ledger_service::meta(body.reason()), deposit)));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositRefunded, items)
{
  return ledger_service::each<Result>(items, post);
}
