#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositChargeBack.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/charge_back on the `admin` server: DepositChargedBack. The payer reversed a deposit:
// what the player still has goes back to the provider, the rest becomes the player's debt.

namespace
{
Receipt post(const DepositChargedBack& body) noexcept
{
  return ledger_service::answer(ledger::templates::deposit::chargedBack(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositChargedBack), body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositChargedBack, items)
{
  return ledger_service::each<Result>(items, post);
}
