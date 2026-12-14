#pragma once

// The read side of the storage port (Storage.hpp), outside any posting transaction: committed data.
// Everything that comes out is a generated model or a strong type, by value; "none" is an empty
// std::optional. A stored row that breaks its model never leaves the storage: it is a Corrupt
// failure.

#include "Account.hpp"
#include "AccountData.hpp"
#include "CheckpointData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryLink.hpp"
#include "MoneyConfigSumData.hpp"
#include "PostingData.hpp"
#include "TransferData.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/StorageResult.hpp"
#include "ledger/core/StorageStatus.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace ledger
{

class StorageReader
{
public:
  virtual ~StorageReader() noexcept = default;

  virtual StorageResult<std::optional<AccountData>> findAccount(const Account& account) noexcept                                        = 0;
  virtual StorageResult<std::optional<AccountData>> account(const AccountId& id) noexcept                                               = 0;
  virtual StorageResult<std::vector<AccountData>> accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept = 0;
  virtual StorageResult<std::optional<JournalEntryData>> journalEntry(const JournalEntryId& id) noexcept                                = 0;
  virtual StorageResult<std::vector<JournalEntryId>> journalEntriesByLink(const JournalEntryLink& link) noexcept                        = 0;
  virtual StorageResult<std::vector<TransferData>> transfersOf(const AccountId& account, std::uint64_t limit) noexcept                  = 0;
  // The newest journal entry of an operation that posted to any of the accounts.
  virtual StorageResult<std::optional<JournalEntryId>> latestJournalEntryOf(const std::vector<AccountId>& accounts,
                                                                            LedgerOperation ledgerOperation) noexcept = 0;

  // Reconciliation scans. `after` is exclusive; absent - from the first.
  virtual StorageResult<std::vector<AccountData>> accountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept                 = 0;
  virtual StorageResult<std::vector<PostingData>> postingsOf(const AccountId& account, const std::optional<Seq>& afterSeq) noexcept                  = 0;
  virtual StorageResult<std::vector<JournalEntryData>> journalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept = 0;
  // Σ balance per money config (money type and currency) of every account.
  virtual StorageResult<std::vector<MoneyConfigSumData>> balanceSumsByMoneyConfig() noexcept = 0;
  // Σ balance per money config of the accounts of one type (invariant I11).
  virtual StorageResult<std::vector<MoneyConfigSumData>> balanceSumsOfType(AccountType type) noexcept = 0;
  // How far reconciliation verified the account, if it did.
  virtual StorageResult<std::optional<CheckpointData>> checkpoint(const AccountId& account) noexcept = 0;
  virtual StorageStatus saveCheckpoint(const CheckpointData& checkpoint) noexcept                    = 0;
};

} // namespace ledger
