#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentRefund.hpp"

#include "LedgerService.hpp"

// POST /tournament/refund on the `admin` server - buy-in and fee back, chips burned.
// TournamentLogicErrorRestore and the tournament part of MaintenanceRestore.

BOXPP_HTTP(LedgerService, LedgerService& service, TournamentRefunded items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::tournamentRefunded));
}
