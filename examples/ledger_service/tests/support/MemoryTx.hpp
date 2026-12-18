#pragma once

#include "storage/engine/StorageTx.hpp"
#include "support/MemoryTables.hpp"

#include <functional>
#include <map>
#include <mutex>
#include <vector>

namespace ledger
{

// A MemoryStorage transaction: it holds the storage's mutex from begin to commit or rollback (or its
// destruction, which rolls back), and keeps an undo log: every insert and every replaced row adds the
// step that takes it back.
class MemoryTx final : public StorageTx
{
public:
  MemoryTx(std::recursive_mutex& mutex, MemoryTables& tables) noexcept;
  ~MemoryTx() noexcept override;

  boxpp::StorageResult<AccountId> resolveAccount(const Account& account) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> resolveAndLockAccounts(const std::vector<Account>& accounts) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryHeaderData>> getByIdempotencyKey(const IdempotencyKey& key) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryId>> getReversal(const JournalEntryId& id) noexcept override;
  boxpp::StorageResult<std::vector<JournalEntryId>> getJournalEntriesWithLink(const JournalEntryLink& link) noexcept override;
  boxpp::StorageResult<WrittenJournalEntryData> writeJournalEntry(const JournalEntryWriteData& write) noexcept override;
  boxpp::StorageResult<void> closeAccount(const AccountId& id) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryData>> getJournalEntry(const JournalEntryId& id) noexcept override;
  boxpp::StorageResult<std::optional<AccountData>> getAccount(const AccountId& id) noexcept override;
  boxpp::StorageResult<void> commit() noexcept override;
  boxpp::StorageResult<void> rollback() noexcept override;

private:
  // The steps writeJournalEntry runs, in order; each undoes itself on rollback.
  boxpp::StorageResult<JournalEntryId> insertJournalEntry(const NewJournalEntryData& getJournalEntry) noexcept;
  boxpp::StorageResult<void> insertLinks(const JournalEntryId& getJournalEntry, const std::vector<JournalEntryLink>& links) noexcept;
  boxpp::StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept;
  boxpp::StorageResult<void> insertPostings(const std::vector<PostingData>& postings) noexcept;
  boxpp::StorageResult<bool> updateAccounts(const std::vector<AccountData>& updated, const std::vector<Seq>& expectedSeqs) noexcept;

  // Puts a row's next model in its table; the undo puts back the one it replaced.
  template<class Id, class Row>
  void replace(std::map<Id, Row>& table, const Id& id, const Row& next) noexcept;
  void undoAll() noexcept;

  std::unique_lock<std::recursive_mutex> lock_;
  MemoryTables& tables_;
  std::vector<std::function<void()>> undo_;
  bool done_ = false;
};

} // namespace ledger
