#include "generated/cpp/models/core/RolledBack.hpp"
#include "generated/cpp/models/storage/AccountDataValidator.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/casino/RollbackLegs.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>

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

Receipt LedgerService::casinoRolledBack(const CasinoRolledBack& request) noexcept
{
  // The legs of the callbacks it names, and their journal entries: the rollback acts on each once.
  std::vector<RolledBack> legs;
  std::vector<ledger::JournalEntryId> journalEntries;
  for (const ledger::ExternalRefId& callbackId : request.target_tx_ids())
  {
    const boxpp::StorageResult<std::vector<JournalEntryData>> read = engine().journalEntriesByLink(ledger::operations::aggregatorTxLink(callbackId));
    const std::vector<JournalEntryData>* const linked              = boxpp::valueOf(read);
    if (!linked)
    {
      return refusedReceipt(ledger::PostingResult::Unavailable, storageErrorText(boxpp::errorOf(read)));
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

std::optional<Account> LedgerService::accountForLegs(const ledger::AccountId& id, std::optional<std::string>& firstReadFailure) noexcept
{
  const boxpp::StorageResult<std::optional<AccountData>> read = storedAccount(id);
  const std::optional<AccountData>* const account             = boxpp::valueOf(read);
  if (!account)
  {
    if (!firstReadFailure)
    {
      firstReadFailure = storageErrorText(boxpp::errorOf(read));
    }

    return std::nullopt;
  }

  return *account ? std::optional<Account>(AccountDataValidator::toAccount(**account)) : std::nullopt;
}
