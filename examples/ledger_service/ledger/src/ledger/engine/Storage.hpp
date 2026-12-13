#pragma once

// The storage port. The engine (engine/ledger.h) implements the posting algorithm once, on top of
// these interfaces; storage/memory_storage.h and storage/postgres_storage.h implement them. No call
// throws: each returns its value or a StorageFailure (core/errors.h).
//
// Everything that goes in or comes out is a generated model (protocol/spec/models: the storage's
// own `…Data`, and Account / JournalEntryLink to look rows up) or a strong type (an id, a seq), by
// value. "None" is an empty std::optional. A stored row that breaks its model never leaves the
// storage: it is a Corrupt failure.

#include "Account.hpp"
#include "AccountData.hpp"
#include "CheckpointData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryHeaderData.hpp"
#include "JournalEntryLink.hpp"
#include "MoneyConfigSumData.hpp"
#include "NewJournalEntryData.hpp"
#include "NewTransferData.hpp"
#include "PostingData.hpp"
#include "TransferData.hpp"
#include "ledger/core/Errors.hpp"
#include "ledger/core/Types.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace ledger
{

// One storage transaction. A Retryable failure means the transaction is dead and has to be retried
// as a whole.
class StorageTx
{
public:
  virtual ~StorageTx() = default;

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
  // transaction stays usable for reads after it.
  virtual StorageResult<JournalEntryId> insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept                 = 0;
  virtual StorageStatus insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept = 0;
  virtual StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept                                 = 0;
  virtual StorageStatus insertPostings(const std::vector<PostingData>& postings) noexcept                                    = 0;
  // Writes the account's balance and seq if the stored seq still equals `expectedSeq`; false
  // otherwise (something wrote around the engine).
  virtual StorageResult<bool> updateAccount(const AccountData& updated, const Seq& expectedSeq) noexcept = 0;
  virtual StorageStatus closeAccount(const AccountId& id) noexcept                                       = 0;
  // The journal entry with its links, transfers and postings, read inside this transaction.
  virtual StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept = 0;
  virtual StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept                = 0;

  // Only for transactions the ledger owns (Storage::begin). A joined transaction belongs to the
  // caller, who commits or rolls back: here both are a Failed failure.
  virtual StorageStatus commit() noexcept   = 0;
  virtual StorageStatus rollback() noexcept = 0;
};

// Read side, outside any posting transaction (committed data).
class StorageReader
{
public:
  virtual ~StorageReader()                                                                                                              = default;
  virtual StorageResult<std::optional<AccountData>> findAccount(const Account& account) noexcept                                        = 0;
  virtual StorageResult<std::optional<AccountData>> account(const AccountId& id) noexcept                                               = 0;
  virtual StorageResult<std::vector<AccountData>> accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept = 0;
  virtual StorageResult<std::optional<JournalEntryData>> journalEntry(const JournalEntryId& id) noexcept                                = 0;
  virtual StorageResult<std::vector<JournalEntryId>> journalEntriesByLink(const JournalEntryLink& link) noexcept                        = 0;
  virtual StorageResult<std::vector<TransferData>> transfersOf(const AccountId& account, std::uint64_t limit) noexcept                  = 0;
  // The newest journal entry of a template that posted to any of the accounts.
  virtual StorageResult<std::optional<JournalEntryId>> latestJournalEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept = 0;

  // Reconciliation scans. `after` is exclusive; absent - from the first.
  virtual StorageResult<std::vector<AccountData>> accountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept                 = 0;
  virtual StorageResult<std::vector<PostingData>> postingsOf(const AccountId& account, const std::optional<Seq>& afterSeq) noexcept                  = 0;
  virtual StorageResult<std::vector<JournalEntryData>> journalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept = 0;
  // Σ balance per money config (money type and currency) of every account.
  virtual StorageResult<std::vector<MoneyConfigSumData>> balanceSumsByMoneyConfig() noexcept = 0;
  // Σ balance per money config of the accounts of one type (invariant I11).
  virtual StorageResult<std::vector<MoneyConfigSumData>> balanceSumsOfType(AccountType type) noexcept = 0;
  // How far reconciliation verified the account, if it did.
  virtual StorageResult<std::optional<CheckpointData>> checkpoint(const AccountId& account) noexcept = 0;
  virtual StorageStatus saveCheckpoint(const CheckpointData& checkpoint) noexcept                    = 0;
};

class Storage : public StorageReader
{
public:
  // A new transaction owned by the ledger, or why none could be opened.
  virtual StorageResult<std::unique_ptr<StorageTx>> begin() noexcept = 0;
};

} // namespace ledger
