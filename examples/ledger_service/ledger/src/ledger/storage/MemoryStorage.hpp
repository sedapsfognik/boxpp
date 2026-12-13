#pragma once

// In-memory storage: the fast implementation for unit tests, and the oracle the PostgreSQL storage
// is compared against in property tests. Transactions are serialized by one mutex (a transaction
// holds it from begin to commit/rollback), with an undo log for rollback. The tables keep the
// generated models themselves, by value, keyed by their strong ids: a read hands out a copy of the
// stored model, a write replaces it with one derived through fields(), and the undo log keeps the one
// it replaced.

#include "ledger/engine/Storage.hpp"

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

  StorageResult<std::optional<AccountData>> findAccount(const Account& account) noexcept override;
  StorageResult<std::optional<AccountData>> account(const AccountId& id) noexcept override;
  StorageResult<std::vector<AccountData>> accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept override;
  StorageResult<std::optional<JournalEntryData>> journalEntry(const JournalEntryId& id) noexcept override;
  StorageResult<std::vector<JournalEntryId>> journalEntriesByLink(const JournalEntryLink& link) noexcept override;
  StorageResult<std::vector<TransferData>> transfersOf(const AccountId& account, std::uint64_t limit) noexcept override;
  StorageResult<std::optional<JournalEntryId>> latestJournalEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept override;
  StorageResult<std::vector<AccountData>> accountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<PostingData>> postingsOf(const AccountId& account, const std::optional<Seq>& afterSeq) noexcept override;
  StorageResult<std::vector<JournalEntryData>> journalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<MoneyConfigSumData>> balanceSumsByMoneyConfig() noexcept override;
  StorageResult<std::vector<MoneyConfigSumData>> balanceSumsOfType(AccountType type) noexcept override;
  StorageResult<std::optional<CheckpointData>> checkpoint(const AccountId& account) noexcept override;
  StorageStatus saveCheckpoint(const CheckpointData& checkpoint) noexcept override;

  // Test hooks.
  void tamperBalance(const AccountId& id, Amount balance) noexcept; // bypasses the engine (for reconciliation tests)
  void injectRetryableFailures(std::uint32_t count) noexcept;       // the next `count` lockAccounts calls fail as Retryable

  struct Data;

private:
  friend class MemoryTx;
  std::recursive_mutex mutex_;
  std::unique_ptr<Data> data_;
};

} // namespace ledger
