#include "support/FaultyTx.hpp"

#include <string>
#include <utility>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger::test
{

FaultyTx::FaultyTx(std::unique_ptr<StorageTx> inner, std::uint32_t& calls, const std::uint32_t failAt, const boxpp::StorageErrorType type) noexcept
  : inner_(std::move(inner))
  , calls_(calls)
  , failAt_(failAt)
  , fault_(type)
{
}

boxpp::StorageResult<AccountId> FaultyTx::resolveAccount(const Account& account) noexcept
{
  return failing() ? boxpp::StorageResult<AccountId>::ofError(error()) : inner_->resolveAccount(account);
}

boxpp::StorageResult<std::vector<AccountData>> FaultyTx::resolveAndLockAccounts(const std::vector<Account>& accounts) noexcept
{
  return failing() ? boxpp::StorageResult<std::vector<AccountData>>::ofError(error()) : inner_->resolveAndLockAccounts(accounts);
}

boxpp::StorageResult<std::vector<AccountData>> FaultyTx::lockAccounts(const std::vector<AccountId>& sortedIds) noexcept
{
  return failing() ? boxpp::StorageResult<std::vector<AccountData>>::ofError(error()) : inner_->lockAccounts(sortedIds);
}

boxpp::StorageResult<std::optional<JournalEntryHeaderData>> FaultyTx::getByIdempotencyKey(const IdempotencyKey& key) noexcept
{
  return failing() ? boxpp::StorageResult<std::optional<JournalEntryHeaderData>>::ofError(error()) : inner_->getByIdempotencyKey(key);
}

boxpp::StorageResult<std::optional<JournalEntryId>> FaultyTx::getReversal(const JournalEntryId& id) noexcept
{
  return failing() ? boxpp::StorageResult<std::optional<JournalEntryId>>::ofError(error()) : inner_->getReversal(id);
}

boxpp::StorageResult<std::vector<JournalEntryId>> FaultyTx::getJournalEntriesWithLink(const JournalEntryLink& link) noexcept
{
  return failing() ? boxpp::StorageResult<std::vector<JournalEntryId>>::ofError(error()) : inner_->getJournalEntriesWithLink(link);
}

boxpp::StorageResult<WrittenJournalEntryData> FaultyTx::writeJournalEntry(const JournalEntryWriteData& write) noexcept
{
  return failing() ? boxpp::StorageResult<WrittenJournalEntryData>::ofError(error()) : inner_->writeJournalEntry(write);
}

boxpp::StorageResult<void> FaultyTx::closeAccount(const AccountId& id) noexcept
{
  return failing() ? boxpp::StorageResult<void>::ofError(error()) : inner_->closeAccount(id);
}

boxpp::StorageResult<std::optional<JournalEntryData>> FaultyTx::getJournalEntry(const JournalEntryId& id) noexcept
{
  return failing() ? boxpp::StorageResult<std::optional<JournalEntryData>>::ofError(error()) : inner_->getJournalEntry(id);
}

boxpp::StorageResult<std::optional<AccountData>> FaultyTx::getAccount(const AccountId& id) noexcept
{
  return failing() ? boxpp::StorageResult<std::optional<AccountData>>::ofError(error()) : inner_->getAccount(id);
}

boxpp::StorageResult<void> FaultyTx::commit() noexcept
{
  return failing() ? boxpp::StorageResult<void>::ofError(error()) : inner_->commit();
}

boxpp::StorageResult<void> FaultyTx::rollback() noexcept
{
  return inner_->rollback();
}

bool FaultyTx::failing() noexcept
{
  return ++calls_ == failAt_;
}

boxpp::StorageError FaultyTx::error() const noexcept
{
  return storageError(fault_, "injected at storage call " + std::to_string(failAt_));
}

} // namespace ledger::test
