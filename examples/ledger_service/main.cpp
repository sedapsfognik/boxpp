#include "service/LedgerService.hpp"

#include <boxpp/service/RunService.hpp>

// The ledger's entrypoint, boxpp's generic main (boxpp::runService, RunService.hpp): `ledger_service
// <settings.json>` reads the settings JSON into LedgerSettings (the spec's resources and the ledger's own
// fields, no unknown key), builds LedgerService (src/service/LedgerService.hpp, over the generated
// LedgerServiceBase: the ledger built in its constructor) from it and serves until shutdown:
// BaseService::start() connects the two HTTP servers, the `ledger` and `ledger_replica` PostgreSQL pools
// and the `payments` RabbitMQ connection, calls onInit() — which checks the chart against the database —
// and only then serves.

int main(int argc, char** argv)
{
  return boxpp::runService<LedgerService>(argc, argv);
}
