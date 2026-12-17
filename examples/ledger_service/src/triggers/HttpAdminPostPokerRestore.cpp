#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRestore.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /poker/restore on the `admin` server - money a crashed game left behind → available.
// MaintenanceRestore: player_in_play(table) or player_in_waitlist(entry) → available.

BOXPP_HTTP(LedgerService, LedgerService& service, PokerRestored items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::pokerRestored));
}
