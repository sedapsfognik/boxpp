#pragma once

// One storage transaction: the write side of the storage port (Storage.hpp). Everything that goes in
// or comes out is a generated model or a strong type, by value; "none" is an empty std::optional.
// No call throws: each returns its value or a boxpp::StorageError.

#include "Account.hpp"
#include "AccountData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryHeaderData.hpp"
#include "JournalEntryLink.hpp"
#include "JournalEntryWriteData.hpp"
#include "LockedAccountsData.hpp"
#include "NewJournalEntryData.hpp"
#include "NewTransferData.hpp"
#include "PostingData.hpp"
#include "WrittenJournalEntryData.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger
{

// A Retryable failure means the transaction is dead and has to be retried as a whole.
class StorageTx
{
public:
  virtual ~StorageTx() noexcept = default;

  // The id of this account, creating it (balance 0, seq 0, open) if needed.
  virtual boxpp::StorageResult<AccountId> resolveAccount(const Account& account) noexcept = 0;
  // Every account of a posting, created (balance 0, seq 0, open) where it doesn't exist yet, and all
  // locked in ascending id order, in one call (one round trip on PostgreSQL); the rows in the order of
  // `accounts`, which hold no account twice.
  virtual boxpp::StorageResult<std::vector<AccountData>> resolveAndLockAccounts(const std::vector<Account>& accounts) noexcept = 0;
  // Locks the accounts (ids in ascending order) and returns them, same order.
  virtual boxpp::StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept = 0;
  // The committed journal entry with this idempotency key (locking read), if any.
  virtual boxpp::StorageResult<std::optional<JournalEntryHeaderData>> findByIdempotencyKey(const IdempotencyKey& key) noexcept = 0;
  // resolveAndLockAccounts, then, under those locks, findByIdempotencyKey: a keyed posting's first
  // step. This default makes the two calls; a storage that can sends them in one round trip.
  virtual boxpp::StorageResult<LockedAccountsData> lockAccountsAndFindPosted(const std::vector<Account>& accounts, const IdempotencyKey& key) noexcept;
  // The committed journal entry reversing `id` (locking read), if any.
  virtual boxpp::StorageResult<std::optional<JournalEntryId>> findReversalOf(const JournalEntryId& id) noexcept = 0;
  // Committed journal entries carrying this link (locking read).
  virtual boxpp::StorageResult<std::vector<JournalEntryId>> journalEntriesWithLink(const JournalEntryLink& link) noexcept = 0;
  // Everything one posting writes, in one call, so a storage can do it in one round trip while the
  // accounts are locked: the journal entry, its links, its transfers and their postings, and each
  // account's new balance and seq (written only if its stored seq is still the expected one) and close.
  // A Duplicate failure when the idempotency key or the reversed journal entry already exists:
  // nothing is written and the transaction stays usable for reads. A ConcurrencyViolation when a seq
  // guard fails (something wrote around the engine): the caller rolls back.
  virtual boxpp::StorageResult<WrittenJournalEntryData> writeJournalEntry(const JournalEntryWriteData& write) noexcept = 0;
  virtual boxpp::StorageResult<void> closeAccount(const AccountId& id) noexcept                                        = 0;
  // The journal entry with its links, transfers and postings, read inside this transaction.
  virtual boxpp::StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept = 0;
  virtual boxpp::StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept                = 0;

  // Only for transactions the ledger owns (Storage::begin). A joined transaction belongs to the
  // caller, who commits or rolls back: here both are an Unavailable failure.
  virtual boxpp::StorageResult<void> commit() noexcept   = 0;
  virtual boxpp::StorageResult<void> rollback() noexcept = 0;
};

} // namespace ledger
