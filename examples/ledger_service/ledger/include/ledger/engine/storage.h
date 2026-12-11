#pragma once

// The storage port. The engine (engine/ledger.h) implements the posting algorithm once, on top of
// these interfaces; storage/memory_storage.h and storage/postgres_storage.h implement them. No call
// throws: each returns its value or a StorageFailure (core/errors.h).

#include "ledger/core/errors.h"
#include "ledger/core/types.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

struct NewJournalEntry
{
  TemplateRef templ;
  UpdateBalanceReason reason{};
  std::string service;
  std::optional<std::string> idempotencyKey = std::nullopt;
  std::string requestHash;
  std::optional<std::string> metadataJson = std::nullopt;
  std::optional<JournalEntryId> reverses  = std::nullopt;
  std::optional<std::string> actor        = std::nullopt;
  std::optional<std::string> comment      = std::nullopt;
};

struct ExistingEntry
{
  JournalEntryId id = 0;
  std::string requestHash;
};

// One storage transaction. A Retryable failure means the transaction is dead and has to be retried
// as a whole.
class StorageTx
{
public:
  virtual ~StorageTx() = default;

  // The id of the account with this key, creating it (balance 0, seq 0, open) if needed.
  virtual StorageResult<AccountId> resolveAccount(const AccountKey& key) noexcept = 0;
  // Locks the accounts (ids in ascending order) and returns their current state, same order.
  virtual StorageResult<std::vector<AccountState>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept = 0;
  // Current committed entry with this idempotency key (locking read), if any.
  virtual StorageResult<std::optional<ExistingEntry>> findByIdempotencyKey(const std::string& key) noexcept = 0;
  // Current committed entry reversing `id` (locking read), if any.
  virtual StorageResult<std::optional<JournalEntryId>> findReversalOf(JournalEntryId id) noexcept = 0;
  // Committed entries carrying this link (locking read).
  virtual StorageResult<std::vector<JournalEntryId>> entriesWithLink(const Link& link) noexcept = 0;
  // A Duplicate failure when the idempotency key or `reverses` already exists; the transaction
  // stays usable for reads after it.
  virtual StorageResult<JournalEntryId> insertEntry(const NewJournalEntry& entry) noexcept         = 0;
  virtual StorageStatus insertLinks(JournalEntryId entry, const std::vector<Link>& links) noexcept = 0;
  virtual StorageResult<TransferId>
  insertTransfer(JournalEntryId entry, AccountId from, AccountId to, Amount amount, const std::optional<std::string>& groupRef) noexcept = 0;
  virtual StorageStatus insertPostings(const std::vector<PostingRecord>& postings) noexcept                                              = 0;
  // Sets balance and seq if the stored seq still equals `expectedSeq`; false otherwise.
  virtual StorageResult<bool> updateAccount(AccountId id, Amount balance, Seq newSeq, Seq expectedSeq) noexcept = 0;
  virtual StorageStatus closeAccount(AccountId id) noexcept                                                     = 0;
  // Full entry with links, transfers and postings, read inside this transaction.
  virtual StorageResult<std::optional<JournalEntryRecord>> loadEntry(JournalEntryId id) noexcept = 0;
  virtual StorageResult<std::optional<AccountRecord>> loadAccount(AccountId id) noexcept         = 0;

  // Only for transactions the ledger owns (Storage::begin). A joined transaction belongs to the
  // caller, who commits or rolls back: here both are a Failed failure.
  virtual StorageStatus commit() noexcept   = 0;
  virtual StorageStatus rollback() noexcept = 0;
};

// Read side, outside any posting transaction (committed data).
class StorageReader
{
public:
  virtual ~StorageReader()                                                                                                         = default;
  virtual StorageResult<std::optional<AccountRecord>> findAccount(const AccountKey& key) noexcept                                  = 0;
  virtual StorageResult<std::optional<AccountRecord>> account(AccountId id) noexcept                                               = 0;
  virtual StorageResult<std::vector<AccountRecord>> accountsOfOwner(OwnerId owner, const std::vector<AccountType>& types) noexcept = 0;
  virtual StorageResult<std::optional<JournalEntryRecord>> entry(JournalEntryId id) noexcept                                       = 0;
  virtual StorageResult<std::vector<JournalEntryId>> entriesByLink(const Link& link) noexcept                                      = 0;
  virtual StorageResult<std::vector<TransferRecord>> transfersOf(AccountId account, std::uint64_t limit) noexcept                  = 0;
  // The newest entry of a template that posted to any of the accounts.
  virtual StorageResult<std::optional<JournalEntryId>> latestEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept = 0;

  // Reconciliation scans.
  virtual StorageResult<std::vector<AccountRecord>> accountsAfter(AccountId afterId, std::uint64_t limit) noexcept          = 0;
  virtual StorageResult<std::vector<PostingRecord>> postingsOf(AccountId account, Seq afterSeq) noexcept                    = 0;
  virtual StorageResult<std::vector<JournalEntryRecord>> entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept = 0;

  struct UnitSum
  {
    Unit unit;
    Amount sum = 0;
  };

  virtual StorageResult<std::vector<UnitSum>> balanceSumsByUnit() noexcept = 0;
  // Σ balance per unit of the accounts of one type (invariant I11).
  virtual StorageResult<std::vector<UnitSum>> balanceSumsOfType(AccountType type) noexcept = 0;

  struct Checkpoint
  {
    Seq seq        = 0;
    Amount balance = 0;
  };

  virtual StorageResult<std::optional<Checkpoint>> checkpoint(AccountId account) noexcept = 0;
  virtual StorageStatus saveCheckpoint(AccountId account, Checkpoint cp) noexcept         = 0;
};

class Storage : public StorageReader
{
public:
  // A new transaction owned by the ledger, or why none could be opened.
  virtual StorageResult<std::unique_ptr<StorageTx>> begin() noexcept = 0;
};

} // namespace ledger
