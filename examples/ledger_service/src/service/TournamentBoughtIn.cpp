#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentBoughtIn(const TournamentBoughtIn& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::boughtIn(request));
}
