#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRelease.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposit/release on the `admin` server: DepositReleased. PRM cleared a held deposit: the whole
// hold repays the player's debt first, the rest becomes available; the hold closes.

namespace
{
Receipt post(const DepositReleased& body) noexcept
{
  return ledger_service::answer(ledger::templates::deposit::released(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositReleased), body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositReleased, items)
{
  return ledger_service::each<Result>(items, post);
}
