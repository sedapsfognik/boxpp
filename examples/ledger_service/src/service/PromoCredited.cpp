#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::promoCredited(const PromoCredited& request) noexcept
{
  return receiptOfPosting(ledger::operations::promo::credited(request));
}
