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
#include "logic/core/Catalog.hpp"
#include "logic/core/ProtocolTypes.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger
{

class StorageReader
{
public:
  virtual ~StorageReader() noexcept = default;

  virtual boxpp::StorageResult<std::optional<AccountData>> getAccount(const Account& account) noexcept                                            = 0;
  virtual boxpp::StorageResult<std::optional<AccountData>> getAccount(const AccountId& id) noexcept                                               = 0;
  virtual boxpp::StorageResult<std::vector<AccountData>> getAccountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept = 0;
  virtual boxpp::StorageResult<std::optional<JournalEntryData>> getJournalEntry(const JournalEntryId& id) noexcept                                = 0;
  virtual boxpp::StorageResult<std::vector<JournalEntryId>> getJournalEntriesByLink(const JournalEntryLink& link) noexcept                        = 0;
  virtual boxpp::StorageResult<std::vector<TransferData>> getTransfers(const AccountId& account, std::uint64_t limit) noexcept                    = 0;
  // The newest journal entry of an operation that posted to any of the accounts.
  virtual boxpp::StorageResult<std::optional<JournalEntryId>> getLatestJournalEntry(const std::vector<AccountId>& accounts,
                                                                                    LedgerOperation ledgerOperation) noexcept = 0;

  // Reconciliation scans. `after` is exclusive; absent - from the first.
  virtual boxpp::StorageResult<std::vector<AccountData>> getAccountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept = 0;
  virtual boxpp::StorageResult<std::vector<JournalEntryData>> getJournalEntriesAfter(const std::optional<JournalEntryId>& after,
                                                                                     std::uint64_t limit) noexcept                             = 0;
  // Σ balance per money config (money type and currency) of every account.
  virtual boxpp::StorageResult<std::vector<MoneyConfigSumData>> getBalanceSumsByMoneyConfig() noexcept = 0;
  // Σ balance per money config of the accounts of one type (invariant I11).
  virtual boxpp::StorageResult<std::vector<MoneyConfigSumData>> getBalanceSumsOfType(AccountType type) noexcept = 0;
  // Reconciliation's checkpoints, a batch of accounts at a time, so a run costs a few round trips
  // per batch, not per account. How far it verified each of the accounts, for those it did:
  virtual boxpp::StorageResult<std::vector<CheckpointData>> getCheckpoints(const std::vector<AccountId>& accounts) noexcept = 0;
  // The postings of the accounts after each one's checkpoint (every posting of an account without
  // one), by account, then seq:
  virtual boxpp::StorageResult<std::vector<PostingData>> getPostingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept = 0;
  // Each account's checkpoint moves to the one given:
  virtual boxpp::StorageResult<void> saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept = 0;

  // Startup: how the stored catalog rows (owner, account ref, link and account types) differ from
  // the C++ catalog, one line per difference; empty when they are in sync. The service refuses to
  // post when they differ.
  virtual boxpp::StorageResult<std::vector<std::string>> verifyCatalog(const Catalog& catalog) noexcept = 0;
};

} // namespace ledger
