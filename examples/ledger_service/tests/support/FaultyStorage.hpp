#pragma once

#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/engine/Storage.hpp"
#include "ledger/storage/MemoryStorage.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ledger::test
{

// MemoryStorage whose next transaction fails at one storage call (0: none).
class FaultyStorage final : public Storage
{
public:
  explicit FaultyStorage(std::shared_ptr<MemoryStorage> inner) noexcept;

  // The next transaction fails at call `failAt` with `fault`; the ones after it don't.
  void failNextAt(std::uint32_t failAt, StorageFault fault) noexcept;

  // Storage calls the last transaction made.
  std::uint32_t calls() const noexcept;

  StorageResult<std::unique_ptr<StorageTx>> begin() noexcept override;
  StorageResult<std::optional<AccountData>> findAccount(const Account& account) noexcept override;
  StorageResult<std::optional<AccountData>> account(const AccountId& id) noexcept override;
  StorageResult<std::vector<AccountData>> accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept override;
  StorageResult<std::optional<JournalEntryData>> journalEntry(const JournalEntryId& id) noexcept override;
  StorageResult<std::vector<JournalEntryId>> journalEntriesByLink(const JournalEntryLink& link) noexcept override;
  StorageResult<std::vector<TransferData>> transfersOf(const AccountId& account, std::uint64_t limit) noexcept override;
  StorageResult<std::optional<JournalEntryId>> latestJournalEntryOf(const std::vector<AccountId>& accounts, LedgerOperation ledgerOperation) noexcept override;
  StorageResult<std::vector<AccountData>> accountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<JournalEntryData>> journalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<MoneyConfigSumData>> balanceSumsByMoneyConfig() noexcept override;
  StorageResult<std::vector<MoneyConfigSumData>> balanceSumsOfType(AccountType type) noexcept override;
  StorageResult<std::vector<CheckpointData>> checkpointsOf(const std::vector<AccountId>& accounts) noexcept override;
  StorageResult<std::vector<PostingData>> postingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept override;
  StorageStatus saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept override;
  StorageResult<std::vector<std::string>> verifyCatalog(const Catalog& catalog) noexcept override;

private:
  std::shared_ptr<MemoryStorage> inner_;
  std::uint32_t calls_  = 0;
  std::uint32_t failAt_ = 0;
  StorageFault fault_   = StorageFault::Failed;
};

} // namespace ledger::test
