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
// `type` instead of reaching the in-memory storage.
class FaultyTx final : public StorageTx
{
public:
  FaultyTx(std::unique_ptr<StorageTx> inner, std::uint32_t& calls, std::uint32_t failAt, boxpp::StorageErrorType type) noexcept;
  boxpp::StorageResult<AccountId> resolveAccount(const Account& account) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> resolveAndLockAccounts(const std::vector<Account>& accounts) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryHeaderData>> findByIdempotencyKey(const IdempotencyKey& key) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryId>> findReversalOf(const JournalEntryId& id) noexcept override;
  boxpp::StorageResult<std::vector<JournalEntryId>> journalEntriesWithLink(const JournalEntryLink& link) noexcept override;
  boxpp::StorageResult<WrittenJournalEntryData> writeJournalEntry(const JournalEntryWriteData& write) noexcept override;
  boxpp::StorageResult<void> closeAccount(const AccountId& id) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept override;
  boxpp::StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept override;

  // A failed commit leaves nothing behind: the in-memory transaction rolls back when dropped.
  boxpp::StorageResult<void> commit() noexcept override;
  boxpp::StorageResult<void> rollback() noexcept override;

private:
  bool failing() noexcept;
  boxpp::StorageError failure() const noexcept;

  std::unique_ptr<StorageTx> inner_;
  std::uint32_t& calls_;
  std::uint32_t failAt_;
  boxpp::StorageErrorType fault_;
};

} // namespace ledger::test
