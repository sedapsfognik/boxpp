#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalWithhold.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawal/withhold on the `admin` server: WithdrawalWithheld. PRM declined a withdrawal:
// pending → withheld, still the player's money, neither playable nor withdrawable (terminal).

namespace
{
Receipt post(const WithdrawalWithheld& body) noexcept
{
  return ledger_service::answer(ledger::templates::withdrawal::withheld(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalWithheld, items)
{
  return ledger_service::each<Result>(items, post);
}
