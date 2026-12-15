#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReserve.hpp"

#include "LedgerService.hpp"

// POST /poker/waitlist/reserve on the `admin` server - join a waitlist: available → the entry.
// WaitlistReserve: available → player_in_waitlist(entry).

BOXPP_HTTP(LedgerService, LedgerService& service, PokerWaitlistReserved items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::pokerWaitlistReserved));
}
