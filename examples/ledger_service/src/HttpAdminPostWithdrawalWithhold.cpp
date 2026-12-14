#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalWithhold.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /withdrawal/withhold on the `admin` server: WithdrawalWithheld. PRM declined a withdrawal:
// pending → withheld, still the player's money, neither playable nor withdrawable (terminal).

namespace
{
Receipt postItem(const WithdrawalWithheld& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::withdrawal::withheld(body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalWithheld, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
