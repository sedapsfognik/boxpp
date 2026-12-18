#include "support/MemoryStorage.hpp"

#include "AccountDataValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/core/ExpectValid.hpp"
#include "support/MemoryRows.hpp"
#include "support/MemoryTables.hpp"
#include "support/MemoryTx.hpp"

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
boxpp::StorageResult<std::vector<MoneyConfigSumData>> balanceSums(const std::map<AccountId, AccountData>& accounts,
                                                                  const std::optional<AccountType>& onlyType) noexcept
{
  std::map<MoneyConfig, Cents> sums;
  for (const auto& [id, account] : accounts)
  {
    if (onlyType && account.typeId() != *onlyType)
    {
      continue;
    }

    const MoneyConfig moneyConfig   = AccountDataValidator::toMoneyConfig(account);
    Cents& sum                      = sums.try_emplace(moneyConfig, asCents(0)).first->second;
    const std::optional<Cents> next = checked::add(sum, account.balance());
    if (!next)
    {
      return boxpp::StorageResult<std::vector<MoneyConfigSumData>>::ofError(boxpp::StorageErrorType::Unavailable,
                                                                            "the balances of money config " + moneyConfig.toJson() + " overflow");
    }

    sum = *next;
  }

  std::vector<MoneyConfigSumData> moneyConfigSums;
  for (const auto& [moneyConfig, total] : sums)
  {
    moneyConfigSums.push_back(expectValid(MoneyConfigSumDataValidator::create({
                                            .moneyTypeId = moneyConfig.moneyTypeId(),
                                            .currencyId  = moneyConfig.currencyId(),
                                            .sum         = total,
                                          }),
                                          "a sum of balances"));
  }

  return boxpp::StorageResult<std::vector<MoneyConfigSumData>>::of(std::move(moneyConfigSums));
}

} // namespace

MemoryStorage::MemoryStorage() noexcept : tables_(std::make_unique<MemoryTables>())
{
}

MemoryStorage::~MemoryStorage() noexcept = default;

boxpp::StorageResult<std::unique_ptr<StorageTx>> MemoryStorage::begin() noexcept
{
  return boxpp::StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<MemoryTx>(mutex_, *tables_));
}

boxpp::StorageResult<std::optional<AccountData>> MemoryStorage::getAccount(const Account& account) noexcept
{
  const std::lock_guard lock(mutex_);
  const AccountId* const id = boxpp::valueAt(tables_->accountIds, account);
  return id ? copyOf(tables_->accounts, *id) : boxpp::StorageResult<std::optional<AccountData>>::of(std::nullopt);
}

boxpp::StorageResult<std::optional<AccountData>> MemoryStorage::getAccount(const AccountId& id) noexcept
{
  const std::lock_guard lock(mutex_);
  return copyOf(tables_->accounts, id);
}

boxpp::StorageResult<std::vector<AccountData>> MemoryStorage::getAccountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  const std::lock_guard lock(mutex_);
  const std::set<AccountType> wanted(types.begin(), types.end());
  std::vector<AccountData> owned;
  for (const auto& [id, storedAccount] : tables_->accounts)
  {
    if (storedAccount.ownerId() == owner && wanted.contains(storedAccount.typeId()))
    {
      owned.push_back(storedAccount);
    }
  }

  return boxpp::StorageResult<std::vector<AccountData>>::of(std::move(owned));
}

boxpp::StorageResult<std::optional<JournalEntryData>> MemoryStorage::getJournalEntry(const JournalEntryId& id) noexcept
{
  const std::lock_guard lock(mutex_);
  return copyOf(tables_->journalEntries, id);
}

boxpp::StorageResult<std::vector<JournalEntryId>> MemoryStorage::getJournalEntriesByLink(const JournalEntryLink& link) noexcept
{
  const std::lock_guard lock(mutex_);
  return boxpp::StorageResult<std::vector<JournalEntryId>>::of(linkedTo(tables_->journalEntriesByLink, link));
}

boxpp::StorageResult<std::optional<JournalEntryId>> MemoryStorage::getLatestJournalEntry(const std::vector<AccountId>& accounts,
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
      const JournalEntryId& journalEntryId       = posting.journalEntryId();
      const JournalEntryData* const journalEntry = boxpp::valueAt(tables_->journalEntries, journalEntryId);
      if (journalEntry && journalEntry->operationId() == ledgerOperation && (!latest || *latest < journalEntryId))
      {
        latest = journalEntryId;
      }
    }
  }

  return boxpp::StorageResult<std::optional<JournalEntryId>>::of(latest);
}

boxpp::StorageResult<std::vector<TransferData>> MemoryStorage::getTransfers(const AccountId& account, std::uint64_t limit) noexcept
{
  const std::lock_guard lock(mutex_);
  std::vector<TransferData> accountTransfers;
  for (const auto& [id, transfer] : tables_->transfers)
  {
    if (accountTransfers.size() >= limit)
    {
      break;
    }

    if (transfer.fromAccountId() == account || transfer.toAccountId() == account)
    {
      accountTransfers.push_back(transfer);
    }
  }

  return boxpp::StorageResult<std::vector<TransferData>>::of(std::move(accountTransfers));
}

boxpp::StorageResult<std::vector<AccountData>> MemoryStorage::getAccountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept
{
  const std::lock_guard lock(mutex_);
  return boxpp::StorageResult<std::vector<AccountData>>::of(rowsAfter(tables_->accounts, after, limit));
}

boxpp::StorageResult<std::vector<JournalEntryData>> MemoryStorage::getJournalEntriesAfter(const std::optional<JournalEntryId>& after,
                                                                                          std::uint64_t limit) noexcept
{
  const std::lock_guard lock(mutex_);
  return boxpp::StorageResult<std::vector<JournalEntryData>>::of(rowsAfter(tables_->journalEntries, after, limit));
}

boxpp::StorageResult<std::vector<MoneyConfigSumData>> MemoryStorage::getBalanceSumsByMoneyConfig() noexcept
{
  const std::lock_guard lock(mutex_);
  return balanceSums(tables_->accounts, std::nullopt);
}

boxpp::StorageResult<std::vector<MoneyConfigSumData>> MemoryStorage::getBalanceSumsOfType(AccountType type) noexcept
{
  const std::lock_guard lock(mutex_);
  return balanceSums(tables_->accounts, type);
}

boxpp::StorageResult<std::vector<CheckpointData>> MemoryStorage::getCheckpoints(const std::vector<AccountId>& accounts) noexcept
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

  return boxpp::StorageResult<std::vector<CheckpointData>>::of(std::move(checkpoints));
}

boxpp::StorageResult<std::vector<PostingData>> MemoryStorage::getPostingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept
{
  const std::lock_guard lock(mutex_);
  std::vector<PostingData> postingsAfter;
  for (const AccountId& account : accounts)
  {
    const CheckpointData* const checkpoint = boxpp::valueAt(tables_->checkpoints, account);
    const std::uint64_t verifiedSeq        = checkpoint ? checkpoint->verifiedSeq().value() : 0;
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

  return boxpp::StorageResult<std::vector<PostingData>>::of(std::move(postingsAfter));
}

boxpp::StorageResult<void> MemoryStorage::saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept
{
  const std::lock_guard lock(mutex_);
  for (const CheckpointData& checkpoint : checkpoints)
  {
    tables_->checkpoints.insert_or_assign(checkpoint.accountId(), checkpoint);
  }

  return boxpp::StorageResult<void>::of();
}

boxpp::StorageResult<std::vector<std::string>> MemoryStorage::verifyCatalog(const Catalog& /*catalog*/) noexcept
{
  return boxpp::StorageResult<std::vector<std::string>>::of({});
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
