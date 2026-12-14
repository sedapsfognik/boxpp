#pragma once

// One storage transaction: the write side of the storage port (Storage.hpp). Everything that goes in
// or comes out is a generated model or a strong type, by value; "none" is an empty std::optional.
// No call throws: each returns its value or a StorageFailure.

#include "Account.hpp"
#include "AccountData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryHeaderData.hpp"
#include "JournalEntryLink.hpp"
#include "NewJournalEntryData.hpp"
#include "NewTransferData.hpp"
#include "PostingData.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/StorageResult.hpp"
#include "ledger/core/StorageStatus.hpp"

#include <optional>
#include <vector>

namespace ledger
{

// A Retryable failure means the transaction is dead and has to be retried as a whole.
class StorageTx
{
public:
  virtual ~StorageTx() noexcept = default;

  // The id of this account, creating it (balance 0, seq 0, open) if needed.
  virtual StorageResult<AccountId> resolveAccount(const Account& account) noexcept = 0;
  // Locks the accounts (ids in ascending order) and returns them, same order.
  virtual StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept = 0;
  // The committed journal entry with this idempotency key (locking read), if any.
  virtual StorageResult<std::optional<JournalEntryHeaderData>> findByIdempotencyKey(const IdempotencyKey& key) noexcept = 0;
  // The committed journal entry reversing `id` (locking read), if any.
  virtual StorageResult<std::optional<JournalEntryId>> findReversalOf(const JournalEntryId& id) noexcept = 0;
  // Committed journal entries carrying this link (locking read).
  virtual StorageResult<std::vector<JournalEntryId>> journalEntriesWithLink(const JournalEntryLink& link) noexcept = 0;
  // A Duplicate failure when the idempotency key or the reversed journal entry already exists; the
  // transaction stays usable for reads after it (nothing failed: the insert did nothing).
  virtual StorageResult<JournalEntryId> insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept                 = 0;
  virtual StorageStatus insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept = 0;
  virtual StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept                                 = 0;
  virtual StorageStatus insertPostings(const std::vector<PostingData>& postings) noexcept                                    = 0;
  // Writes each account's balance and seq (`updated`) if its stored seq still equals the matching
  // `expectedSeqs` (same order, same size), in one statement: a posting's accounts cost one round
  // trip under the locks, not one each. False when any didn't match (something wrote around the
  // engine); the transaction is then rolled back.
  virtual StorageResult<bool> updateAccounts(const std::vector<AccountData>& updated, const std::vector<Seq>& expectedSeqs) noexcept = 0;
  virtual StorageStatus closeAccount(const AccountId& id) noexcept                                                                   = 0;
  // The journal entry with its links, transfers and postings, read inside this transaction.
  virtual StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept = 0;
  virtual StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept                = 0;

  // Only for transactions the ledger owns (Storage::begin). A joined transaction belongs to the
  // caller, who commits or rolls back: here both are a Failed failure.
  virtual StorageStatus commit() noexcept   = 0;
  virtual StorageStatus rollback() noexcept = 0;
};

} // namespace ledger
