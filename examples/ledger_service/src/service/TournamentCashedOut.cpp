#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentCashedOut(const TournamentCashedOut& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::cashedOut(request));
}
