#include "support/FaultyTx.hpp"

#include "ledger/core/StorageFailures.hpp"

#include <string>
#include <utility>

namespace ledger::test
{

FaultyTx::FaultyTx(std::unique_ptr<StorageTx> inner, std::uint32_t& calls, const std::uint32_t failAt, const StorageFault fault) noexcept
  : inner_(std::move(inner))
  , calls_(calls)
  , failAt_(failAt)
  , fault_(fault)
{
}

StorageResult<AccountId> FaultyTx::resolveAccount(const Account& account) noexcept
{
  return failing() ? StorageResult<AccountId>::fail(failure()) : inner_->resolveAccount(account);
}

StorageResult<std::vector<AccountData>> FaultyTx::lockAccounts(const std::vector<AccountId>& sortedIds) noexcept
{
  return failing() ? StorageResult<std::vector<AccountData>>::fail(failure()) : inner_->lockAccounts(sortedIds);
}

StorageResult<std::optional<JournalEntryHeaderData>> FaultyTx::findByIdempotencyKey(const IdempotencyKey& key) noexcept
{
  return failing() ? StorageResult<std::optional<JournalEntryHeaderData>>::fail(failure()) : inner_->findByIdempotencyKey(key);
}

StorageResult<std::optional<JournalEntryId>> FaultyTx::findReversalOf(const JournalEntryId& id) noexcept
{
  return failing() ? StorageResult<std::optional<JournalEntryId>>::fail(failure()) : inner_->findReversalOf(id);
}

StorageResult<std::vector<JournalEntryId>> FaultyTx::journalEntriesWithLink(const JournalEntryLink& link) noexcept
{
  return failing() ? StorageResult<std::vector<JournalEntryId>>::fail(failure()) : inner_->journalEntriesWithLink(link);
}

StorageResult<JournalEntryId> FaultyTx::insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept
{
  return failing() ? StorageResult<JournalEntryId>::fail(failure()) : inner_->insertJournalEntry(journalEntry);
}

StorageStatus FaultyTx::insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept
{
  return failing() ? StorageStatus(failure()) : inner_->insertLinks(journalEntry, links);
}

StorageResult<TransferId> FaultyTx::insertTransfer(const NewTransferData& transfer) noexcept
{
  return failing() ? StorageResult<TransferId>::fail(failure()) : inner_->insertTransfer(transfer);
}

StorageStatus FaultyTx::insertPostings(const std::vector<PostingData>& postings) noexcept
{
  return failing() ? StorageStatus(failure()) : inner_->insertPostings(postings);
}

StorageResult<bool> FaultyTx::updateAccounts(const std::vector<AccountData>& updated, const std::vector<Seq>& expectedSeqs) noexcept
{
  return failing() ? StorageResult<bool>::fail(failure()) : inner_->updateAccounts(updated, expectedSeqs);
}

StorageStatus FaultyTx::closeAccount(const AccountId& id) noexcept
{
  return failing() ? StorageStatus(failure()) : inner_->closeAccount(id);
}

StorageResult<std::optional<JournalEntryData>> FaultyTx::loadJournalEntry(const JournalEntryId& id) noexcept
{
  return failing() ? StorageResult<std::optional<JournalEntryData>>::fail(failure()) : inner_->loadJournalEntry(id);
}

StorageResult<std::optional<AccountData>> FaultyTx::loadAccount(const AccountId& id) noexcept
{
  return failing() ? StorageResult<std::optional<AccountData>>::fail(failure()) : inner_->loadAccount(id);
}

StorageStatus FaultyTx::commit() noexcept
{
  return failing() ? StorageStatus(failure()) : inner_->commit();
}

StorageStatus FaultyTx::rollback() noexcept
{
  return inner_->rollback();
}

bool FaultyTx::failing() noexcept
{
  return ++calls_ == failAt_;
}

StorageFailure FaultyTx::failure() const noexcept
{
  return storageFailure(fault_, "injected at storage call " + std::to_string(failAt_));
}

} // namespace ledger::test
