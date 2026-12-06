#pragma once

// The storage port. The engine (engine/ledger.h) implements the posting algorithm once, on top of
// these interfaces; storage/memory_storage.h and storage/mysql_storage.h implement them.

#include "ledger/core/types.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

struct NewJournalEntry
{
  TemplateRef templ;
  ReasonCode reason = 0;
  std::string service;
  std::optional<std::string> idempotencyKey;
  std::string requestHash;
  std::optional<std::string> metadataJson;
  std::optional<JournalEntryId> reverses;
  std::optional<std::string> actor;
  std::optional<std::string> comment;
};

struct ExistingEntry
{
  JournalEntryId id = 0;
  std::string requestHash;
};

// One storage transaction. Every method may throw StorageError; RetryableError means the
// transaction is dead and has to be retried as a whole.
class StorageTx
{
public:
  virtual ~StorageTx() = default;

  // Returns the id of the account with this key, creating it (balance 0, seq 0, open) if needed.
  virtual AccountId resolveAccount(const AccountKey& key) = 0;
  // Locks the accounts (ids in ascending order) and returns their current state, same order.
  virtual std::vector<AccountState> lockAccounts(const std::vector<AccountId>& sortedIds) = 0;
  // Current committed entry with this idempotency key (locking read), if any.
  virtual std::optional<ExistingEntry> findByIdempotencyKey(const std::string& key) = 0;
  // Current committed entry reversing `id` (locking read), if any.
  virtual std::optional<JournalEntryId> findReversalOf(JournalEntryId id) = 0;
  // Throws DuplicateEntryError if the idempotency key or `reverses` already exists.
  virtual JournalEntryId insertEntry(const NewJournalEntry& entry)                                                                                 = 0;
  virtual void insertLinks(JournalEntryId entry, const std::vector<Link>& links)                                                                   = 0;
  virtual TransferId insertTransfer(JournalEntryId entry, AccountId from, AccountId to, Amount amount, const std::optional<std::string>& groupRef) = 0;
  virtual void insertPostings(const std::vector<PostingRecord>& postings)                                                                          = 0;
  // Sets balance and seq if the stored seq still equals `expectedSeq`; returns false otherwise.
  virtual bool updateAccount(AccountId id, Amount balance, Seq newSeq, Seq expectedSeq) = 0;
  virtual void closeAccount(AccountId id)                                               = 0;
  // Full entry with links, transfers and postings, read inside this transaction.
  virtual std::optional<JournalEntryRecord> loadEntry(JournalEntryId id) = 0;
  virtual std::optional<AccountRecord> loadAccount(AccountId id)         = 0;

  // Only for transactions the ledger owns (Storage::begin). A joined transaction belongs to the
  // caller, who commits or rolls back.
  virtual void commit()   = 0;
  virtual void rollback() = 0;
};

// Read side, outside any posting transaction (committed data).
class StorageReader
{
public:
  virtual ~StorageReader()                                                                                   = default;
  virtual std::optional<AccountRecord> findAccount(const AccountKey& key)                                    = 0;
  virtual std::optional<AccountRecord> account(AccountId id)                                                 = 0;
  virtual std::vector<AccountRecord> accountsOfOwner(OwnerId owner, const std::vector<AccountTypeId>& types) = 0;
  virtual std::optional<JournalEntryRecord> entry(JournalEntryId id)                                         = 0;
  virtual std::vector<JournalEntryId> entriesByLink(const Link& link)                                        = 0;
  virtual std::vector<TransferRecord> transfersOf(AccountId account, std::size_t limit)                      = 0;
  // The newest entry of a template that posted to any of the accounts.
  virtual std::optional<JournalEntryId> latestEntryOf(const std::vector<AccountId>& accounts, TemplateId templ) = 0;

  // Reconciliation scans.
  virtual std::vector<AccountRecord> accountsAfter(AccountId afterId, std::size_t limit)          = 0;
  virtual std::vector<PostingRecord> postingsOf(AccountId account, Seq afterSeq)                  = 0;
  virtual std::vector<JournalEntryRecord> entriesAfter(JournalEntryId afterId, std::size_t limit) = 0;
  struct UnitSum
  {
    Unit unit;
    Amount sum = 0;
  };
  virtual std::vector<UnitSum> balanceSumsByUnit() = 0;
  // Σ balance per unit of the accounts of one type (invariant I11).
  virtual std::vector<UnitSum> balanceSumsOfType(AccountTypeId type) = 0;
  struct Checkpoint
  {
    Seq seq        = 0;
    Amount balance = 0;
  };
  virtual std::optional<Checkpoint> checkpoint(AccountId account) = 0;
  virtual void saveCheckpoint(AccountId account, Checkpoint cp)   = 0;
};

class Storage : public StorageReader
{
public:
  // A new transaction owned by the ledger.
  virtual std::unique_ptr<StorageTx> begin() = 0;
};

} // namespace ledger
