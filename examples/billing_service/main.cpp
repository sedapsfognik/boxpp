#include "service/BillingService.hpp"

#include <boxpp/service/RunService.hpp>

// Billing's entrypoint, boxpp's generic main (boxpp::runService, RunService.hpp): `billing_service
// <settings.json>` reads the settings JSON into BillingSettings (the three HTTP servers, the `billing`
// PostgreSQL pool, the `events` RabbitMQ connection, the services billing calls, rates, limits, each PSP's
// credentials; no unknown key), builds BillingService (src/service/BillingService.hpp, over the generated
// BillingServiceBase) from it — the one object that owns everything — and serves until shutdown. The
// service, and the HTTP transport its clients share, is gone before libcurl is cleaned up.

int main(int argc, char** argv)
{
  return boxpp::runService<BillingService>(argc, argv);
}
