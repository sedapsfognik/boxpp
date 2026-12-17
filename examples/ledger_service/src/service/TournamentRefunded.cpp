#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentRefunded(const TournamentRefunded& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::refunded(request));
}
