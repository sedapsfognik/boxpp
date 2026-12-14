#pragma once

#include "ledger/engine/StorageTx.hpp"
#include "ledger/storage/detail/MemoryTables.hpp"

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
