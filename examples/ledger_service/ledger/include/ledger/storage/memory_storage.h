#pragma once

// In-memory storage: the fast implementation for unit tests, and the oracle the PostgreSQL storage
// is compared against in property tests. Transactions are serialized by one mutex (a transaction
// holds it from begin to commit/rollback), with an undo log for rollback.

#include "ledger/engine/storage.h"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>

namespace ledger
{

class MemoryStorage final : public Storage, public std::enable_shared_from_this<MemoryStorage>
{
public:
  MemoryStorage() noexcept;
  ~MemoryStorage() override;

  StorageResult<std::unique_ptr<StorageTx>> begin() noexcept override;

  StorageResult<std::optional<AccountRecord>> findAccount(const AccountKey& key) noexcept override;
  StorageResult<std::optional<AccountRecord>> account(AccountId id) noexcept override;
  StorageResult<std::vector<AccountRecord>> accountsOfOwner(OwnerId owner, const std::vector<AccountType>& types) noexcept override;
  StorageResult<std::optional<JournalEntryRecord>> entry(JournalEntryId id) noexcept override;
  StorageResult<std::vector<JournalEntryId>> entriesByLink(const Link& link) noexcept override;
  StorageResult<std::vector<TransferRecord>> transfersOf(AccountId account, std::uint64_t limit) noexcept override;
  StorageResult<std::optional<JournalEntryId>> latestEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept override;
  StorageResult<std::vector<AccountRecord>> accountsAfter(AccountId afterId, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<PostingRecord>> postingsOf(AccountId account, Seq afterSeq) noexcept override;
  StorageResult<std::vector<JournalEntryRecord>> entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<UnitSum>> balanceSumsByUnit() noexcept override;
  StorageResult<std::vector<UnitSum>> balanceSumsOfType(AccountType type) noexcept override;
  StorageResult<std::optional<Checkpoint>> checkpoint(AccountId account) noexcept override;
  StorageStatus saveCheckpoint(AccountId account, Checkpoint cp) noexcept override;

  // Test hooks.
  void tamperBalance(AccountId id, Amount balance) noexcept;  // bypasses the engine (for reconciliation tests)
  void injectRetryableFailures(std::uint32_t count) noexcept; // the next `count` lockAccounts calls fail as Retryable

  struct Data;

private:
  friend class MemoryTx;
  std::recursive_mutex mutex_;
  std::unique_ptr<Data> data_;
};

} // namespace ledger
