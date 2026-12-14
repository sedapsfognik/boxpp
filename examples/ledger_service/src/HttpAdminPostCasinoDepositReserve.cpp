#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositReserve.hpp"

#include "ledger/operations/casino/CasinoOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /casino/deposit/reserve on the `admin` server - reserve a qualifying deposit for a casino bonus.
// CasinoDepositReserved: available → player_bonus_deposit(deposit).

namespace
{
Receipt postItem(const CasinoDepositReserved& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::casino::depositReserved(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoDepositReserved, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
