#pragma once

#include "logic/core/ProtocolTypes.hpp"
#include "storage/engine/Storage.hpp"
#include "support/MemoryStorage.hpp"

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

  // The next transaction fails at call `failAt` with `type`; the ones after it don't.
  void failNextAt(std::uint32_t failAt, boxpp::StorageErrorType type) noexcept;

  // Storage calls the last transaction made.
  std::uint32_t calls() const noexcept;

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
  boxpp::StorageResult<std::vector<std::string>> verifyCatalog(const Catalog& catalog) noexcept override;

private:
  std::shared_ptr<MemoryStorage> inner_;
  std::uint32_t calls_           = 0;
  std::uint32_t failAt_          = 0;
  boxpp::StorageErrorType fault_ = boxpp::StorageErrorType::Unavailable;
};

} // namespace ledger::test
