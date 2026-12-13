#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReturn.hpp"

#include "ledger/templates/poker/PokerTemplates.hpp"
#include "src/Ledger.hpp"

// POST /poker/waitlist/return on the `admin` server - leave a waitlist: the whole entry → available.
// WaitlistReturn: the whole entry back to available; the entry closes.

namespace
{
Receipt post(const PokerWaitlistReturned& body) noexcept
{
  return ledger_service::answer(ledger::templates::poker::waitlistReturned(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerWaitlistReturned, items)
{
  return ledger_service::each<Result>(items, post);
}
