#pragma once

#include "ledger/engine/StorageTx.hpp"
#include "ledger/storage/Lease.hpp"

#include <vector>

#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

// A PostgreSQL transaction: one the ledger owns, on a borrowed connection (PostgresStorage::begin),
// or the caller's own, joined (PostgresStorage::join), which it never commits or rolls back. An owned
// transaction still open when it is destroyed is rolled back.
class PostgresTx final : public StorageTx
{
public:
  // Owned: a borrowed connection (`connection`, held by `lease`) on which BEGIN already ran.
  PostgresTx(Lease lease, sqlpp::postgresql::connection& connection) noexcept;
  // Joined: the caller's connection and transaction.
  explicit PostgresTx(sqlpp::postgresql::connection& connection) noexcept;
  ~PostgresTx() noexcept override;

  StorageResult<AccountId> resolveAccount(const Account& account) noexcept override;
  StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override;
  StorageResult<std::optional<JournalEntryHeaderData>> findByIdempotencyKey(const IdempotencyKey& key) noexcept override;
  StorageResult<std::optional<JournalEntryId>> findReversalOf(const JournalEntryId& id) noexcept override;
  StorageResult<std::vector<JournalEntryId>> journalEntriesWithLink(const JournalEntryLink& link) noexcept override;
  StorageResult<JournalEntryId> insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept override;
  StorageStatus insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept override;
  StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept override;
  StorageStatus insertPostings(const std::vector<PostingData>& postings) noexcept override;
  StorageResult<bool> updateAccounts(const std::vector<AccountData>& updated, const std::vector<Seq>& expectedSeqs) noexcept override;
  StorageStatus closeAccount(const AccountId& id) noexcept override;
  StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept override;
  StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept override;
  StorageStatus commit() noexcept override;
  StorageStatus rollback() noexcept override;

private:
  Lease lease_;
  sqlpp::postgresql::connection& connection_;
  bool owned_;
  bool done_ = false;
};

} // namespace ledger::pg
