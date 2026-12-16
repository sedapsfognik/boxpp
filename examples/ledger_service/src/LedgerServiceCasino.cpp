#include "LedgerService.hpp"
#include "generated/cpp/models/core/RolledBack.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"
#include "ledger/operations/casino/RollbackLegs.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>

// Casino: the aggregator's callbacks (bets, wins, rollbacks) and the casino bonus's life
// (src/ledger/operations/casino/), each posted as one journal entry, answered as its item's Receipt.

namespace
{

// The journal entry a casino callback posted, among the journal entries linked to its id: the one
// keyed by the callback (a rollback links its targets too); nullptr when none is.
const JournalEntryData* callbackJournalEntry(const std::vector<JournalEntryData>& linked, const std::string& callbackId) noexcept
{
  const std::string key = "casino:" + callbackId;
  for (const JournalEntryData& journalEntry : linked)
  {
    if (journalEntry.idempotency_key() && journalEntry.idempotency_key()->value() == key)
    {
      return &journalEntry;
    }
  }

  return nullptr;
}

} // namespace

Receipt LedgerService::casinoBetPlaced(const CasinoBetPlaced& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::betPlaced(request));
}

Receipt LedgerService::casinoBonusActivated(const CasinoBonusActivated& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::bonusActivated(request));
}

Receipt LedgerService::casinoBonusSettled(const CasinoBonusSettled& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::bonusSettled(request));
}

Receipt LedgerService::casinoBonusWinHeld(const CasinoBonusWinHeld& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::bonusWinHeld(request));
}

Receipt LedgerService::casinoDepositReleased(const CasinoDepositReleased& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::depositReleased(request));
}

Receipt LedgerService::casinoDepositReserved(const CasinoDepositReserved& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::depositReserved(request));
}

Receipt LedgerService::casinoRolledBack(const CasinoRolledBack& request) noexcept
{
  // The legs of the callbacks it names, and their journal entries: the rollback acts on each once.
  std::vector<RolledBack> legs;
  std::vector<ledger::JournalEntryId> journalEntries;
  for (const ledger::ExternalRefId& callbackId : request.target_tx_ids())
  {
    const ledger::StorageResult<std::vector<JournalEntryData>> read = engine().journalEntriesByLink(ledger::operations::aggregatorTxLink(callbackId));
    const std::vector<JournalEntryData>* const linked               = ledger::valueOf(read);
    if (!linked)
    {
      return refusedReceipt(ledger::PostingResult::Unavailable, storageFailureText(ledger::failureOf(read)));
    }

    const JournalEntryData* const callback = callbackJournalEntry(*linked, callbackId.value());
    if (!callback)
    {
      return refusedReceipt(ledger::PostingResult::PreconditionFailed, "rollback target not posted: " + callbackId.value());
    }

    // The first account read that failed inside legsOf, which asks for the accounts it needs.
    std::optional<std::string> firstReadFailure;
    const std::vector<RolledBack> callbackLegs = ledger::operations::casino::legsOf(*callback,
                                                                                    [this, &firstReadFailure](const ledger::AccountId& accountId) noexcept
                                                                                    {
                                                                                      return accountForLegs(accountId, firstReadFailure);
                                                                                    });
    if (firstReadFailure)
    {
      return refusedReceipt(ledger::PostingResult::Unavailable, *firstReadFailure);
    }

    legs.insert(legs.end(), callbackLegs.begin(), callbackLegs.end());
    journalEntries.push_back(callback->id());
  }

  return receiptOfPosting(ledger::operations::casino::rolledBack(request, legs, journalEntries));
}

Receipt LedgerService::casinoWinPaid(const CasinoWinPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::winPaid(request));
}
