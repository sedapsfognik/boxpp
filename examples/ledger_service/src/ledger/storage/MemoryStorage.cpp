#include "ledger/storage/MemoryStorage.hpp"

#include "AccountDataValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "ledger/core/AsCents.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/JsonText.hpp"
#include "ledger/storage/detail/MemoryRows.hpp"
#include "ledger/storage/detail/MemoryTables.hpp"
#include "ledger/storage/detail/MemoryTx.hpp"

#include <map>
#include <set>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

namespace
{

// Σ balance per money config of the accounts (of one type, or all), ascending by money config.
StorageResult<std::vector<MoneyConfigSumData>> balanceSums(const std::map<AccountId, AccountData>& accounts,
                                                           const std::optional<AccountType>& onlyType) noexcept
{
  std::map<MoneyConfig, Cents> sums;
  for (const auto& [id, account] : accounts)
  {
    if (onlyType && account.type_id() != *onlyType)
    {
      continue;
    }
    const MoneyConfig moneyConfig   = AccountDataValidator::toMoneyConfig(account);
    Cents& sum                      = sums.try_emplace(moneyConfig, asCents(0)).first->second;
    const std::optional<Cents> next = checked::add(sum, account.balance());
    if (!next)
    {
      return StorageResult<std::vector<MoneyConfigSumData>>::fail(StorageFault::Failed, "the balances of money config " + jsonText(moneyConfig) + " overflow");
    }
    sum = *next;
  }
  std::vector<MoneyConfigSumData> moneyConfigSums;
  for (const auto& [moneyConfig, total] : sums)
  {
    moneyConfigSums.push_back(expectValid(MoneyConfigSumDataValidator::create({
                                            .money_type_id = moneyConfig.money_type_id(),
                                            .currency_id   = moneyConfig.currency_id(),
                                            .sum           = total,
                                          }),
                                          "a sum of balances"));
  }
  return StorageResult<std::vector<MoneyConfigSumData>>::of(std::move(moneyConfigSums));
}

} // namespace

MemoryStorage::MemoryStorage() noexcept : tables_(std::make_unique<MemoryTables>())
{
}

MemoryStorage::~MemoryStorage() noexcept = default;

StorageResult<std::unique_ptr<StorageTx>> MemoryStorage::begin() noexcept
{
  return StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<MemoryTx>(mutex_, *tables_));
}

StorageResult<std::optional<AccountData>> MemoryStorage::findAccount(const Account& account) noexcept
{
  const std::lock_guard lock(mutex_);
  const AccountId* const id = boxpp::valueAt(tables_->accountIds, account);
  return id ? copyOf(tables_->accounts, *id) : StorageResult<std::optional<AccountData>>::of(std::nullopt);
}

StorageResult<std::optional<AccountData>> MemoryStorage::account(const AccountId& id) noexcept
{
  const std::lock_guard lock(mutex_);
  return copyOf(tables_->accounts, id);
}

StorageResult<std::vector<AccountData>> MemoryStorage::accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  const std::lock_guard lock(mutex_);
  const std::set<AccountType> wanted(types.begin(), types.end());
  std::vector<AccountData> owned;
  for (const auto& [id, storedAccount] : tables_->accounts)
  {
    if (storedAccount.owner_id() == owner && wanted.contains(storedAccount.type_id()))
    {
      owned.push_back(storedAccount);
    }
  }
  return StorageResult<std::vector<AccountData>>::of(std::move(owned));
}

StorageResult<std::optional<JournalEntryData>> MemoryStorage::journalEntry(const JournalEntryId& id) noexcept
{
  const std::lock_guard lock(mutex_);
  return copyOf(tables_->journalEntries, id);
}

StorageResult<std::vector<JournalEntryId>> MemoryStorage::journalEntriesByLink(const JournalEntryLink& link) noexcept
{
  const std::lock_guard lock(mutex_);
  return StorageResult<std::vector<JournalEntryId>>::of(linkedTo(tables_->journalEntriesByLink, link));
}

StorageResult<std::optional<JournalEntryId>> MemoryStorage::latestJournalEntryOf(const std::vector<AccountId>& accounts,
                                                                                 const LedgerOperation ledgerOperation) noexcept
{
  const std::lock_guard lock(mutex_);
  std::optional<JournalEntryId> latest;
  for (const AccountId& account : accounts)
  {
    const std::vector<PostingData>* const postings = boxpp::valueAt(tables_->postingsByAccount, account);
    if (!postings)
    {
      continue;
    }
    for (const PostingData& posting : *postings)
    {
      const JournalEntryId& id                   = posting.journal_entry_id();
      const JournalEntryData* const journalEntry = boxpp::valueAt(tables_->journalEntries, id);
      if (journalEntry && journalEntry->operation_id() == ledgerOperation && (!latest || *latest < id))
      {
        latest = id;
      }
    }
  }
  return StorageResult<std::optional<JournalEntryId>>::of(latest);
}

StorageResult<std::vector<TransferData>> MemoryStorage::transfersOf(const AccountId& account, std::uint64_t limit) noexcept
{
  const std::lock_guard lock(mutex_);
  std::vector<TransferData> accountTransfers;
  for (const auto& [id, transfer] : tables_->transfers)
  {
    if (accountTransfers.size() >= limit)
    {
      break;
    }
    if (transfer.from_account_id() == account || transfer.to_account_id() == account)
    {
      accountTransfers.push_back(transfer);
    }
  }
  return StorageResult<std::vector<TransferData>>::of(std::move(accountTransfers));
}

StorageResult<std::vector<AccountData>> MemoryStorage::accountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept
{
  const std::lock_guard lock(mutex_);
  return StorageResult<std::vector<AccountData>>::of(rowsAfter(tables_->accounts, after, limit));
}

StorageResult<std::vector<JournalEntryData>> MemoryStorage::journalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept
{
  const std::lock_guard lock(mutex_);
  return StorageResult<std::vector<JournalEntryData>>::of(rowsAfter(tables_->journalEntries, after, limit));
}

StorageResult<std::vector<MoneyConfigSumData>> MemoryStorage::balanceSumsByMoneyConfig() noexcept
{
  const std::lock_guard lock(mutex_);
  return balanceSums(tables_->accounts, std::nullopt);
}

StorageResult<std::vector<MoneyConfigSumData>> MemoryStorage::balanceSumsOfType(AccountType type) noexcept
{
  const std::lock_guard lock(mutex_);
  return balanceSums(tables_->accounts, type);
}

StorageResult<std::vector<CheckpointData>> MemoryStorage::checkpointsOf(const std::vector<AccountId>& accounts) noexcept
{
  const std::lock_guard lock(mutex_);
  std::vector<CheckpointData> checkpoints;
  for (const AccountId& account : accounts)
  {
    if (const CheckpointData* const checkpoint = boxpp::valueAt(tables_->checkpoints, account))
    {
      checkpoints.push_back(*checkpoint);
    }
  }
  return StorageResult<std::vector<CheckpointData>>::of(std::move(checkpoints));
}

StorageResult<std::vector<PostingData>> MemoryStorage::postingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept
{
  const std::lock_guard lock(mutex_);
  std::vector<PostingData> postingsAfter;
  for (const AccountId& account : accounts)
  {
    const CheckpointData* const checkpoint = boxpp::valueAt(tables_->checkpoints, account);
    const std::uint64_t verifiedSeq        = checkpoint ? checkpoint->verified_seq().value() : 0;
    if (const std::vector<PostingData>* const postings = boxpp::valueAt(tables_->postingsByAccount, account))
    {
      for (const PostingData& posting : *postings)
      {
        if (verifiedSeq < posting.seq().value())
        {
          postingsAfter.push_back(posting);
        }
      }
    }
  }
  return StorageResult<std::vector<PostingData>>::of(std::move(postingsAfter));
}

StorageStatus MemoryStorage::saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept
{
  const std::lock_guard lock(mutex_);
  for (const CheckpointData& checkpoint : checkpoints)
  {
    tables_->checkpoints.insert_or_assign(checkpoint.account_id(), checkpoint);
  }
  return std::nullopt;
}

StorageResult<std::vector<std::string>> MemoryStorage::verifyCatalog(const Catalog& /*catalog*/) noexcept
{
  return StorageResult<std::vector<std::string>>::of({});
}

void MemoryStorage::tamperBalance(const AccountId& id, const Cents& balance) noexcept
{
  const std::lock_guard lock(mutex_);
  const AccountData* const stored = boxpp::valueAt(tables_->accounts, id);
  if (!stored)
  {
    return;
  }
  AccountData::Fields fields = stored->fields();
  fields.balance             = balance;
  tables_->accounts.insert_or_assign(id, expectValid(AccountDataValidator::create(fields), "a tampered account"));
}

void MemoryStorage::injectRetryableFailures(std::uint32_t count) noexcept
{
  const std::lock_guard lock(mutex_);
  tables_->injectedFailures = count;
}

} // namespace ledger
