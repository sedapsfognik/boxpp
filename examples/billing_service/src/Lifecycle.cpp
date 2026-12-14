#include "generated/cpp/service/BillingService/BillingService.hpp"
#include "src/glue/BillingLifetime.hpp"

// BillingService lifecycle hooks. boxpp creates and wires every resource the spec declares — the three
// HTTP servers, the `billing` PostgreSQL pool, the `events` RabbitMQ connection — and the scheduler;
// onInit() runs last, so Billing is built on a pool that is already up.

bool BillingService::onInit() noexcept
{
  return billing_service::startBilling(*this);
}

void BillingService::onShutdown() noexcept
{
  billing_service::stopBilling();
}
