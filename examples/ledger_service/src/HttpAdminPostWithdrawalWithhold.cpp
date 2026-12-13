#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalWithhold.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawal/withhold on the `admin` server: WithdrawalWithheld. PRM declined a withdrawal:
// pending → withheld, still the player's money, neither playable nor withdrawable (terminal).

namespace
{
Receipt post(const WithdrawalWithheld& body) noexcept
{
  const ledger::templates::withdrawal::Args withdrawal{
    .player          = body.player_id().value(),
    .funds           = ledger_service::fundsOf(*body.funds()),
    .provider        = ledger_service::providerRef(body.provider()),
    .transactionUuid = body.transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body.provider_tx_id()),
  };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::withdrawal::withheld(ledger_service::meta(body.reason()), withdrawal)));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalWithheld, items)
{
  return ledger_service::each<Result>(items, post);
}
