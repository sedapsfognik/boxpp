#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentClosed(const TournamentClosed& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::closed(request));
}
