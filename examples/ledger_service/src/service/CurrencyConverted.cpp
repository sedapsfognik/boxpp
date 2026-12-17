#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::currencyConverted(const CurrencyConverted& request) noexcept
{
  return receiptOfPosting(ledger::operations::currency::converted(request));
}
