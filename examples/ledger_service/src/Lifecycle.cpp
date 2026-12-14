#include "generated/cpp/service/LedgerService/LedgerService.hpp"
#include "src/glue/LedgerLifetime.hpp"

// LedgerService lifecycle hooks. boxpp creates and wires every resource the spec declares — the two
// HTTP servers, the `ledger` PostgreSQL pool, the `payments` RabbitMQ connection — and the
// scheduler; onInit() runs last, so the ledger is built on a pool that is already up.

bool LedgerService::onInit() noexcept
{
  return ledger_service::startLedger(*this);
}

void LedgerService::onShutdown() noexcept
{
  ledger_service::stopLedger();
}
