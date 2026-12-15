#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRestore.hpp"

#include "LedgerService.hpp"

// POST /poker/restore on the `admin` server - money a crashed game left behind → available.
// MaintenanceRestore: player_in_play(table) or player_in_waitlist(entry) → available.

BOXPP_HTTP(LedgerService, LedgerService& service, PokerRestored items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::pokerRestored));
}
