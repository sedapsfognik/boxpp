#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::managedFlushed(const ManagedFlushed& request) noexcept
{
  return receiptOfPosting(ledger::operations::managed::flushed(request));
}
