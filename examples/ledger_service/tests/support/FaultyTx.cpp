#include "support/FaultyTx.hpp"

#include <string>
#include <utility>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger::test
{

FaultyTx::FaultyTx(std::unique_ptr<StorageTx> inner, std::uint32_t& calls, const std::uint32_t failAt, const boxpp::StorageFault fault) noexcept
  : inner_(std::move(inner))
  , calls_(calls)
  , failAt_(failAt)
  , fault_(fault)
{
}

boxpp::StorageResult<AccountId> FaultyTx::resolveAccount(const Account& account) noexcept
{
  return failing() ? boxpp::StorageResult<AccountId>::fail(failure()) : inner_->resolveAccount(account);
}

boxpp::StorageResult<std::vector<AccountData>> FaultyTx::resolveAndLockAccounts(const std::vector<Account>& accounts) noexcept
{
  return failing() ? boxpp::StorageResult<std::vector<AccountData>>::fail(failure()) : inner_->resolveAndLockAccounts(accounts);
}

boxpp::StorageResult<std::vector<AccountData>> FaultyTx::lockAccounts(const std::vector<AccountId>& sortedIds) noexcept
{
  return failing() ? boxpp::StorageResult<std::vector<AccountData>>::fail(failure()) : inner_->lockAccounts(sortedIds);
}

boxpp::StorageResult<std::optional<JournalEntryHeaderData>> FaultyTx::findByIdempotencyKey(const IdempotencyKey& key) noexcept
{
  return failing() ? boxpp::StorageResult<std::optional<JournalEntryHeaderData>>::fail(failure()) : inner_->findByIdempotencyKey(key);
}

boxpp::StorageResult<std::optional<JournalEntryId>> FaultyTx::findReversalOf(const JournalEntryId& id) noexcept
{
  return failing() ? boxpp::StorageResult<std::optional<JournalEntryId>>::fail(failure()) : inner_->findReversalOf(id);
}

boxpp::StorageResult<std::vector<JournalEntryId>> FaultyTx::journalEntriesWithLink(const JournalEntryLink& link) noexcept
{
  return failing() ? boxpp::StorageResult<std::vector<JournalEntryId>>::fail(failure()) : inner_->journalEntriesWithLink(link);
}

boxpp::StorageResult<WrittenJournalEntryData> FaultyTx::writeJournalEntry(const JournalEntryWriteData& write) noexcept
{
  return failing() ? boxpp::StorageResult<WrittenJournalEntryData>::fail(failure()) : inner_->writeJournalEntry(write);
}

boxpp::StorageResult<void> FaultyTx::closeAccount(const AccountId& id) noexcept
{
  return failing() ? boxpp::StorageResult<void>::fail(failure()) : inner_->closeAccount(id);
}

boxpp::StorageResult<std::optional<JournalEntryData>> FaultyTx::loadJournalEntry(const JournalEntryId& id) noexcept
{
  return failing() ? boxpp::StorageResult<std::optional<JournalEntryData>>::fail(failure()) : inner_->loadJournalEntry(id);
}

boxpp::StorageResult<std::optional<AccountData>> FaultyTx::loadAccount(const AccountId& id) noexcept
{
  return failing() ? boxpp::StorageResult<std::optional<AccountData>>::fail(failure()) : inner_->loadAccount(id);
}

boxpp::StorageResult<void> FaultyTx::commit() noexcept
{
  return failing() ? boxpp::StorageResult<void>::fail(failure()) : inner_->commit();
}

boxpp::StorageResult<void> FaultyTx::rollback() noexcept
{
  return inner_->rollback();
}

bool FaultyTx::failing() noexcept
{
  return ++calls_ == failAt_;
}

boxpp::StorageFailure FaultyTx::failure() const noexcept
{
  return storageFailure(fault_, "injected at storage call " + std::to_string(failAt_));
}

} // namespace ledger::test
