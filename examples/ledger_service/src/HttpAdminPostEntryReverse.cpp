#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostEntryReverse.hpp"

#include "LedgerService.hpp"

// POST /entry/reverse on the `admin` server: posts the mirror image of an entry. Entries are never
// edited or deleted; a reversal is the correction. At most once per entry (a repeat answers
// AlreadyPosted), and a reversal itself can't be reversed (422).

BOXPP_HTTP(LedgerService, LedgerService& service, EntryReversed items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::entryReversed));
}
