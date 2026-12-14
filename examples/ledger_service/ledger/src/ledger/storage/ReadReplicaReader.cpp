#include "ledger/storage/ReadReplicaReader.hpp"

#include <utility>

namespace ledger
{

ReadReplicaReader::ReadReplicaReader(std::shared_ptr<StorageReader> replica, std::shared_ptr<StorageReader> primary) noexcept
  : replica_(std::move(replica))
  , primary_(std::move(primary))
{
}

StorageResult<std::optional<AccountData>> ReadReplicaReader::findAccount(const Account& account) noexcept
{
  return replica_->findAccount(account);
}

StorageResult<std::optional<AccountData>> ReadReplicaReader::account(const AccountId& id) noexcept
{
  return replica_->account(id);
}

StorageResult<std::vector<AccountData>> ReadReplicaReader::accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  return replica_->accountsOfOwner(owner, types);
}

StorageResult<std::optional<JournalEntryData>> ReadReplicaReader::journalEntry(const JournalEntryId& id) noexcept
{
  return replica_->journalEntry(id);
}

StorageResult<std::vector<JournalEntryId>> ReadReplicaReader::journalEntriesByLink(const JournalEntryLink& link) noexcept
{
  return replica_->journalEntriesByLink(link);
}

StorageResult<std::vector<TransferData>> ReadReplicaReader::transfersOf(const AccountId& account, const std::uint64_t limit) noexcept
{
  return replica_->transfersOf(account, limit);
}

StorageResult<std::optional<JournalEntryId>> ReadReplicaReader::latestJournalEntryOf(const std::vector<AccountId>& accounts,
                                                                                     const LedgerOperation ledgerOperation) noexcept
{
  return replica_->latestJournalEntryOf(accounts, ledgerOperation);
}

StorageResult<std::vector<AccountData>> ReadReplicaReader::accountsAfter(const std::optional<AccountId>& after, const std::uint64_t limit) noexcept
{
  return replica_->accountsAfter(after, limit);
}

StorageResult<std::vector<JournalEntryData>> ReadReplicaReader::journalEntriesAfter(const std::optional<JournalEntryId>& after,
                                                                                    const std::uint64_t limit) noexcept
{
  return replica_->journalEntriesAfter(after, limit);
}

StorageResult<std::vector<MoneyConfigSumData>> ReadReplicaReader::balanceSumsByMoneyConfig() noexcept
{
  return replica_->balanceSumsByMoneyConfig();
}

StorageResult<std::vector<MoneyConfigSumData>> ReadReplicaReader::balanceSumsOfType(const AccountType type) noexcept
{
  return replica_->balanceSumsOfType(type);
}

StorageResult<std::vector<CheckpointData>> ReadReplicaReader::checkpointsOf(const std::vector<AccountId>& accounts) noexcept
{
  return replica_->checkpointsOf(accounts);
}

StorageResult<std::vector<PostingData>> ReadReplicaReader::postingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept
{
  return replica_->postingsSinceCheckpoints(accounts);
}

StorageStatus ReadReplicaReader::saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept
{
  return primary_->saveCheckpoints(checkpoints);
}

} // namespace ledger
