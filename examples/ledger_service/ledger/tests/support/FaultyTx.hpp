#pragma once

#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/engine/StorageTx.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace ledger::test
{

// A transaction whose `failAt`-th storage call (counted across the whole posting) fails with
// `fault` instead of reaching the in-memory storage.
class FaultyTx final : public StorageTx
{
public:
  FaultyTx(std::unique_ptr<StorageTx> inner, std::uint32_t& calls, std::uint32_t failAt, StorageFault fault) noexcept;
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

  // A failed commit leaves nothing behind: the in-memory transaction rolls back when dropped.
  StorageStatus commit() noexcept override;
  StorageStatus rollback() noexcept override;

private:
  bool failing() noexcept;
  StorageFailure failure() const noexcept;

  std::unique_ptr<StorageTx> inner_;
  std::uint32_t& calls_;
  std::uint32_t failAt_;
  StorageFault fault_;
};

} // namespace ledger::test
