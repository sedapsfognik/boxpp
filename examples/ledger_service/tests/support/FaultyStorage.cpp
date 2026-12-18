#include "support/FaultyStorage.hpp"

#include "support/FaultyTx.hpp"

#include <utility>

namespace ledger::test
{

FaultyStorage::FaultyStorage(std::shared_ptr<MemoryStorage> inner) noexcept : inner_(std::move(inner))
{
}

void FaultyStorage::failNextAt(const std::uint32_t failAt, const boxpp::StorageErrorType type) noexcept
{
  failAt_ = failAt;
  fault_  = type;
}

std::uint32_t FaultyStorage::calls() const noexcept
{
  return calls_;
}

boxpp::StorageResult<std::unique_ptr<StorageTx>> FaultyStorage::begin() noexcept
{
  boxpp::StorageResult<std::unique_ptr<StorageTx>> transaction = inner_->begin();
  if (!transaction.ok())
  {
    return transaction;
  }

  calls_                     = 0;
  const std::uint32_t failAt = failAt_;
  failAt_                    = 0;
  return boxpp::StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<FaultyTx>(std::move(*transaction.value), calls_, failAt, fault_));
}

boxpp::StorageResult<std::optional<AccountData>> FaultyStorage::getAccount(const Account& account) noexcept
{
  return inner_->getAccount(account);
}

boxpp::StorageResult<std::optional<AccountData>> FaultyStorage::getAccount(const AccountId& id) noexcept
{
  return inner_->getAccount(id);
}

boxpp::StorageResult<std::vector<AccountData>> FaultyStorage::getAccountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  return inner_->getAccountsOfOwner(owner, types);
}

boxpp::StorageResult<std::optional<JournalEntryData>> FaultyStorage::getJournalEntry(const JournalEntryId& id) noexcept
{
  return inner_->getJournalEntry(id);
}

boxpp::StorageResult<std::vector<JournalEntryId>> FaultyStorage::getJournalEntriesByLink(const JournalEntryLink& link) noexcept
{
  return inner_->getJournalEntriesByLink(link);
}

boxpp::StorageResult<std::vector<TransferData>> FaultyStorage::getTransfers(const AccountId& account, const std::uint64_t limit) noexcept
{
  return inner_->getTransfers(account, limit);
}

boxpp::StorageResult<std::optional<JournalEntryId>> FaultyStorage::getLatestJournalEntry(const std::vector<AccountId>& accounts,
                                                                                         const LedgerOperation ledgerOperation) noexcept
{
  return inner_->getLatestJournalEntry(accounts, ledgerOperation);
}

boxpp::StorageResult<std::vector<AccountData>> FaultyStorage::getAccountsAfter(const std::optional<AccountId>& after, const std::uint64_t limit) noexcept
{
  return inner_->getAccountsAfter(after, limit);
}

boxpp::StorageResult<std::vector<JournalEntryData>> FaultyStorage::getJournalEntriesAfter(const std::optional<JournalEntryId>& after,
                                                                                          const std::uint64_t limit) noexcept
{
  return inner_->getJournalEntriesAfter(after, limit);
}

boxpp::StorageResult<std::vector<MoneyConfigSumData>> FaultyStorage::getBalanceSumsByMoneyConfig() noexcept
{
  return inner_->getBalanceSumsByMoneyConfig();
}

boxpp::StorageResult<std::vector<MoneyConfigSumData>> FaultyStorage::getBalanceSumsOfType(const AccountType type) noexcept
{
  return inner_->getBalanceSumsOfType(type);
}

boxpp::StorageResult<std::vector<CheckpointData>> FaultyStorage::getCheckpoints(const std::vector<AccountId>& accounts) noexcept
{
  return inner_->getCheckpoints(accounts);
}

boxpp::StorageResult<std::vector<PostingData>> FaultyStorage::getPostingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept
{
  return inner_->getPostingsSinceCheckpoints(accounts);
}

boxpp::StorageResult<void> FaultyStorage::saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept
{
  return inner_->saveCheckpoints(checkpoints);
}

boxpp::StorageResult<std::vector<std::string>> FaultyStorage::verifyCatalog(const Catalog& catalog) noexcept
{
  return inner_->verifyCatalog(catalog);
}

} // namespace ledger::test
