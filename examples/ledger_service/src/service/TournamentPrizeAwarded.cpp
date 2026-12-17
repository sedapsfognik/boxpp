#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentPrizeAwarded(const TournamentPrizeAwarded& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::prizeAwarded(request));
}
