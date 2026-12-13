#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDebtWriteOff.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /debt/write_off on the `admin` server: DebtWrittenOff. The house forgives the player's whole
// debt in the money type and currency. Actor and comment are required.

namespace
{
Receipt post(const DebtWrittenOff& body) noexcept
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::debt::writtenOff(ledger_service::meta(ledger_api::UpdateBalanceReason::DebtWrittenOff, body.actor().value(), body.comment().value()),
                                        body.player_id().value(),
                                        ledger_service::unitOf(*body.money_config()),
                                        body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, DebtWrittenOff, items)
{
  return ledger_service::each<Result>(items, post);
}
