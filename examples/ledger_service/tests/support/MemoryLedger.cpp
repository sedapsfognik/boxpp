#include "support/MemoryLedger.hpp"

#include "ledger/operations/chart/ShardCount.hpp"
#include "ledger/reconcile/Reconciler.hpp"
#include "support/Fund.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestReconcileOptions.hpp"

#include <string>

namespace ledger::test
{

CheckedReads MemoryLedger::reads() const noexcept
{
  return CheckedReads{ledger};
}

Cents MemoryLedger::available(const std::uint64_t player, const MoneyConfig& moneyConfig) const noexcept
{
  return reads().balance(availableAccount(player, moneyConfig));
}

Cents MemoryLedger::balance(const Account& account) const noexcept
{
  return reads().balance(account);
}

std::optional<AccountData> MemoryLedger::account(const Account& account) const noexcept
{
  return reads().account(account);
}

std::optional<JournalEntryData> MemoryLedger::journalEntry(const JournalEntryId& id) const noexcept
{
  return reads().journalEntry(id);
}

std::optional<JournalEntryData> MemoryLedger::journalEntry(const PostingOutcome& outcome) const noexcept
{
  return reads().journalEntry(outcome);
}

std::vector<JournalEntryData> MemoryLedger::journalEntriesByLink(const JournalEntryLink& link) const noexcept
{
  return reads().journalEntriesByLink(link);
}

std::vector<AccountData>
MemoryLedger::balancesOf(const OwnerType ownerType, const std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig) const noexcept
{
  return reads().balancesOf(ownerType, owner, moneyConfig);
}

std::int64_t MemoryLedger::shardsBalance(const AccountType type, const MoneyConfig& moneyConfig, const std::string& refPrefix) const noexcept
{
  std::int64_t sum = 0;
  for (std::uint32_t shard = 0; shard < chart::shardCount(type); ++shard)
  {
    sum += balance(anyAccount(type, 0, moneyConfig, refPrefix + std::to_string(shard))).value();
  }

  return sum;
}

std::optional<JournalEntryId>
MemoryLedger::latestJournalEntryOf(const std::uint64_t owner, const AccountType type, const LedgerOperation ledgerOperation) const noexcept
{
  return reads().latestJournalEntryOf(owner, type, ledgerOperation);
}

void MemoryLedger::fund(const std::uint64_t player, const std::int64_t amount, const MoneyConfig& moneyConfig) noexcept
{
  test::fund(ledger, availableAccount(player, moneyConfig), amount, "fund:" + std::to_string(player) + ":" + std::to_string(++fundSeq_));
}

ReconcileReport MemoryLedger::reconcile() noexcept
{
  Reconciler reconciler(*catalog, *storage, *storage);
  return reconciler.run(testReconcileOptions());
}

} // namespace ledger::test
