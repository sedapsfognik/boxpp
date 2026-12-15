#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReturn.hpp"

#include "LedgerService.hpp"

// POST /poker/waitlist/return on the `admin` server - leave a waitlist: the whole entry → available.
// WaitlistReturn: the whole entry back to available; the entry closes.

BOXPP_HTTP(LedgerService, LedgerService& service, PokerWaitlistReturned items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::pokerWaitlistReturned));
}
