#include "support/FaultyStorage.hpp"

#include "support/FaultyTx.hpp"

#include <utility>

namespace ledger::test
{

FaultyStorage::FaultyStorage(std::shared_ptr<MemoryStorage> inner) noexcept : inner_(std::move(inner))
{
}

void FaultyStorage::failNextAt(const std::uint32_t failAt, const StorageFault fault) noexcept
{
  failAt_ = failAt;
  fault_  = fault;
}

std::uint32_t FaultyStorage::calls() const noexcept
{
  return calls_;
}

StorageResult<std::unique_ptr<StorageTx>> FaultyStorage::begin() noexcept
{
  StorageResult<std::unique_ptr<StorageTx>> transaction = inner_->begin();
  if (!transaction.ok())
  {
    return transaction;
  }

  calls_                     = 0;
  const std::uint32_t failAt = failAt_;
  failAt_                    = 0;
  return StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<FaultyTx>(std::move(*transaction.value), calls_, failAt, fault_));
}

StorageResult<std::optional<AccountData>> FaultyStorage::findAccount(const Account& account) noexcept
{
  return inner_->findAccount(account);
}

StorageResult<std::optional<AccountData>> FaultyStorage::account(const AccountId& id) noexcept
{
  return inner_->account(id);
}

StorageResult<std::vector<AccountData>> FaultyStorage::accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  return inner_->accountsOfOwner(owner, types);
}

StorageResult<std::optional<JournalEntryData>> FaultyStorage::journalEntry(const JournalEntryId& id) noexcept
{
  return inner_->journalEntry(id);
}

StorageResult<std::vector<JournalEntryId>> FaultyStorage::journalEntriesByLink(const JournalEntryLink& link) noexcept
{
  return inner_->journalEntriesByLink(link);
}

StorageResult<std::vector<TransferData>> FaultyStorage::transfersOf(const AccountId& account, const std::uint64_t limit) noexcept
{
  return inner_->transfersOf(account, limit);
}

StorageResult<std::optional<JournalEntryId>> FaultyStorage::latestJournalEntryOf(const std::vector<AccountId>& accounts,
                                                                                 const LedgerOperation ledgerOperation) noexcept
{
  return inner_->latestJournalEntryOf(accounts, ledgerOperation);
}

StorageResult<std::vector<AccountData>> FaultyStorage::accountsAfter(const std::optional<AccountId>& after, const std::uint64_t limit) noexcept
{
  return inner_->accountsAfter(after, limit);
}

StorageResult<std::vector<JournalEntryData>> FaultyStorage::journalEntriesAfter(const std::optional<JournalEntryId>& after, const std::uint64_t limit) noexcept
{
  return inner_->journalEntriesAfter(after, limit);
}

StorageResult<std::vector<MoneyConfigSumData>> FaultyStorage::balanceSumsByMoneyConfig() noexcept
{
  return inner_->balanceSumsByMoneyConfig();
}

StorageResult<std::vector<MoneyConfigSumData>> FaultyStorage::balanceSumsOfType(const AccountType type) noexcept
{
  return inner_->balanceSumsOfType(type);
}

StorageResult<std::vector<CheckpointData>> FaultyStorage::checkpointsOf(const std::vector<AccountId>& accounts) noexcept
{
  return inner_->checkpointsOf(accounts);
}

StorageResult<std::vector<PostingData>> FaultyStorage::postingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept
{
  return inner_->postingsSinceCheckpoints(accounts);
}

StorageStatus FaultyStorage::saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept
{
  return inner_->saveCheckpoints(checkpoints);
}

StorageResult<std::vector<std::string>> FaultyStorage::verifyCatalog(const Catalog& catalog) noexcept
{
  return inner_->verifyCatalog(catalog);
}

} // namespace ledger::test
