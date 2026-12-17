#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReserve.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /poker/waitlist/reserve on the `admin` server - join a waitlist: available → the entry.
// WaitlistReserve: available → player_in_waitlist(entry).

BOXPP_HTTP(LedgerService, LedgerService& service, PokerWaitlistReserved items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::pokerWaitlistReserved));
}
