#pragma once

// Reconciliation on a read-only replica: every read from the replica's storage, the checkpoints it
// saves through the primary's (a replica takes no writes). A replica lags the primary by
// milliseconds to seconds; what a run reads is consistent with itself (a posting's rows and its
// accounts arrive together) and a little behind, which the next run catches up on. The checkpoints
// it reads back may lag the ones it saved, so a run may re-check a few postings: never fewer.

#include "ledger/engine/StorageReader.hpp"

#include <memory>

namespace ledger
{

class ReadReplicaReader final : public StorageReader
{
public:
  ReadReplicaReader(std::shared_ptr<StorageReader> replica, std::shared_ptr<StorageReader> primary) noexcept;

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
  // Through the primary.
  StorageStatus saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept override;

private:
  std::shared_ptr<StorageReader> replica_;
  std::shared_ptr<StorageReader> primary_;
};

} // namespace ledger
