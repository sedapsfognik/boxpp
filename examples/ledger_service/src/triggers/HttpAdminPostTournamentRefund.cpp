#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentRefund.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /tournament/refund on the `admin` server - buy-in and fee back, chips burned.
// TournamentLogicErrorRestore and the tournament part of MaintenanceRestore.

BOXPP_HTTP(LedgerService, LedgerService& service, TournamentRefunded items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::tournamentRefunded));
}
