#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::managedToppedUp(const ManagedToppedUp& request) noexcept
{
  return receiptOfPosting(ledger::operations::managed::toppedUp(request));
}
