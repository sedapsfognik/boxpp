#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostReversals.hpp"
#include "src/Ledger.hpp"

// POST /reversals on the `admin` server: posts the mirror image of an entry. Entries are never
// edited or deleted; a reversal is the correction. At most once per entry (a repeat answers
// AlreadyPosted), and a reversal itself can't be reversed (422).

// clang-format off
BOXPP_HTTP(LedgerService, Reversal, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().reverse(body->entry().value(),
                                                                 static_cast<ledger::ReasonCode>(ledger_api::toInt(body->reason())),
                                                                 ledger_service::kServiceName,
                                                                 body->actor(),
                                                                 body->comment()));
}
