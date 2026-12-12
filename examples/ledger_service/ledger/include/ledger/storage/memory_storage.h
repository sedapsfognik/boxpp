#pragma once

// In-memory storage: the fast implementation for unit tests, and the oracle the PostgreSQL storage
// is compared against in property tests. Transactions are serialized by one mutex (a transaction
// holds it from begin to commit/rollback), with an undo log for rollback. The tables keep the
// generated models themselves (built by storage/rows.h): a read hands out the stored model, a write
// replaces it with a new one, and the undo log keeps the one it replaced.

#include "ledger/engine/storage.h"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace ledger
{

class MemoryStorage final : public Storage, public std::enable_shared_from_this<MemoryStorage>
{
public:
  MemoryStorage() noexcept;
  ~MemoryStorage() override;

  StorageResult<std::unique_ptr<StorageTx>> begin() noexcept override;

  StorageResult<AccountRow::CPtr> findAccount(const AccountKey& key) noexcept override;
  StorageResult<AccountRow::CPtr> account(AccountId id) noexcept override;
  StorageResult<std::vector<AccountRow::CPtr>> accountsOfOwner(OwnerId owner, const std::vector<AccountType>& types) noexcept override;
  StorageResult<StoredEntry::CPtr> entry(JournalEntryId id) noexcept override;
  StorageResult<std::vector<JournalEntryId>> entriesByLink(const Link& link) noexcept override;
  StorageResult<std::vector<TransferRow::CPtr>> transfersOf(AccountId account, std::uint64_t limit) noexcept override;
  StorageResult<std::optional<JournalEntryId>> latestEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept override;
  StorageResult<std::vector<AccountRow::CPtr>> accountsAfter(AccountId afterId, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<PostingRow::CPtr>> postingsOf(AccountId account, Seq afterSeq) noexcept override;
  StorageResult<std::vector<StoredEntry::CPtr>> entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<UnitSum::CPtr>> balanceSumsByUnit() noexcept override;
  StorageResult<std::vector<UnitSum::CPtr>> balanceSumsOfType(AccountType type) noexcept override;
  StorageResult<CheckpointRow::CPtr> checkpoint(AccountId account) noexcept override;
  StorageStatus saveCheckpoint(const CheckpointRow& row) noexcept override;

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
