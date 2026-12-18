#pragma once

#include "Account.hpp"
#include "AccountData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryLink.hpp"
#include "MoneyConfig.hpp"
#include "PostingOutcome.hpp"
#include "ReconcileReport.hpp"
#include "logic/core/Catalog.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/operations/chart/StandardCatalog.hpp"
#include "storage/engine/Ledger.hpp"
#include "support/CheckedReads.hpp"
#include "support/MemoryStorage.hpp"
#include "support/TestMoney.hpp"
#include "support/TestOptions.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ledger::test
{

// A ledger over in-memory storage, with the reads and funding the tests share.
struct MemoryLedger
{
  CheckedReads reads() const noexcept;
  // Player `player`'s available money.
  Cents available(std::uint64_t player, const MoneyConfig& moneyConfig = kEur) const noexcept;
  Cents getBalance(const Account& account) const noexcept;
  std::optional<AccountData> getAccount(const Account& account) const noexcept;
  std::optional<JournalEntryData> getJournalEntry(const JournalEntryId& id) const noexcept;
  std::optional<JournalEntryData> getJournalEntry(const PostingOutcome& outcome) const noexcept;
  std::vector<JournalEntryData> getJournalEntriesByLink(const JournalEntryLink& link) const noexcept;
  std::vector<AccountData> getBalances(OwnerType ownerType, std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig = std::nullopt) const noexcept;
  std::optional<JournalEntryId> getLatestJournalEntry(std::uint64_t owner, AccountType type, LedgerOperation ledgerOperation) const noexcept;
  // A sharded type's balance: the sum of its shards, refs `refPrefix` + 0 … chart::getShardCount - 1
  // ("Skrill:", "BR:" or none), owned by no one.
  std::int64_t shardsBalance(AccountType type, const MoneyConfig& moneyConfig = kEur, const std::string& refPrefix = {}) const noexcept;

  // Credits player `player`'s available money (any other account: test::fund).
  void fund(std::uint64_t player, std::int64_t amount, const MoneyConfig& moneyConfig = kEur) noexcept;

  ReconcileReport reconcile() noexcept;

  std::shared_ptr<Catalog> catalog       = chart::getStandardCatalog();
  std::shared_ptr<MemoryStorage> storage = std::make_shared<MemoryStorage>();
  Ledger ledger{catalog, storage, testOptions()};

private:
  std::uint64_t fundSeq_ = 0;
};

} // namespace ledger::test
