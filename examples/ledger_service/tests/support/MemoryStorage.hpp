#pragma once

// In-memory storage: the fast implementation for unit tests, and the oracle the PostgreSQL storage
// is compared against in property tests. Transactions are serialized by one mutex (a transaction
// holds it from begin to commit/rollback), with an undo log for rollback. The tables keep the
// generated models themselves, by value, keyed by their strong ids: a read hands out a copy of the
// stored model, a write replaces it with one derived through fields(), and the undo log keeps the one
// it replaced.

#include "storage/engine/Storage.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

struct MemoryTables;

class MemoryStorage final : public Storage
{
public:
  MemoryStorage() noexcept;
  ~MemoryStorage() noexcept override;

  boxpp::StorageResult<std::unique_ptr<StorageTx>> begin() noexcept override;

  boxpp::StorageResult<std::optional<AccountData>> getAccount(const Account& account) noexcept override;
  boxpp::StorageResult<std::optional<AccountData>> getAccount(const AccountId& id) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> getAccountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryData>> getJournalEntry(const JournalEntryId& id) noexcept override;
  boxpp::StorageResult<std::vector<JournalEntryId>> getJournalEntriesByLink(const JournalEntryLink& link) noexcept override;
  boxpp::StorageResult<std::vector<TransferData>> getTransfers(const AccountId& account, std::uint64_t limit) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryId>> getLatestJournalEntry(const std::vector<AccountId>& accounts,
                                                                            LedgerOperation ledgerOperation) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> getAccountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept override;
  boxpp::StorageResult<std::vector<JournalEntryData>> getJournalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept override;
  boxpp::StorageResult<std::vector<MoneyConfigSumData>> getBalanceSumsByMoneyConfig() noexcept override;
  boxpp::StorageResult<std::vector<MoneyConfigSumData>> getBalanceSumsOfType(AccountType type) noexcept override;
  boxpp::StorageResult<std::vector<CheckpointData>> getCheckpoints(const std::vector<AccountId>& accounts) noexcept override;
  boxpp::StorageResult<std::vector<PostingData>> getPostingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept override;
  boxpp::StorageResult<void> saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept override;
  // Always in sync: the memory storage keeps no catalog tables, the engine's catalog is the only one.
  boxpp::StorageResult<std::vector<std::string>> verifyCatalog(const Catalog& catalog) noexcept override;

  // Test hooks.
  void tamperBalance(const AccountId& id, const Cents& balance) noexcept; // bypasses the engine (for reconciliation tests)
  void injectRetryableFailures(std::uint32_t count) noexcept;             // the next `count` lockAccounts calls fail as Retryable

private:
  std::recursive_mutex mutex_;
  std::unique_ptr<MemoryTables> tables_;
};

} // namespace ledger
