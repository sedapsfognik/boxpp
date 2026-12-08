#include "generated/cpp/service/LedgerService/LedgerService.hpp"
#include "src/Ledger.hpp"

// LedgerService lifecycle hooks. boxpp creates and wires every resource the spec declares — the two
// HTTP servers, the `ledger` PostgreSQL pool, the `payments` RabbitMQ connection — and the
// scheduler; onInit() runs last, so the ledger is built on a pool that is already up.

bool LedgerService::onInit()
{
  return ledger_service::start(*this);
}

void LedgerService::onShutdown()
{
  ledger_service::stop();
}
