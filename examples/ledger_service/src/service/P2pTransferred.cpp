#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::p2pTransferred(const P2pTransferred& request) noexcept
{
  return receiptOfPosting(ledger::operations::p2p::transferred(request));
}
