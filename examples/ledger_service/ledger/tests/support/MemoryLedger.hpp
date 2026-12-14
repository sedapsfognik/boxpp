#pragma once

#include "Account.hpp"
#include "AccountData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryLink.hpp"
#include "MoneyConfig.hpp"
#include "PostingOutcome.hpp"
#include "ReconcileReport.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/storage/MemoryStorage.hpp"
#include "ledger/templates/chart/StandardCatalog.hpp"
#include "support/CheckedReads.hpp"
#include "support/TestMoney.hpp"
#include "support/TestOptions.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace ledger::test
{

// A ledger over in-memory storage, with the reads and funding the tests share.
struct MemoryLedger
{
  std::shared_ptr<Catalog> catalog       = chart::standardCatalog();
  std::shared_ptr<MemoryStorage> storage = std::make_shared<MemoryStorage>();
  Ledger ledger{catalog, storage, testOptions()};

  CheckedReads reads() const noexcept;
  // Player `player`'s available money.
  Amount available(std::uint64_t player, const MoneyConfig& moneyConfig = kEur) const noexcept;
  Amount balance(const Account& account) const noexcept;
  std::optional<AccountData> account(const Account& account) const noexcept;
  std::optional<JournalEntryData> journalEntry(const JournalEntryId& id) const noexcept;
  std::optional<JournalEntryData> journalEntry(const PostingOutcome& outcome) const noexcept;
  std::vector<JournalEntryData> journalEntriesByLink(const JournalEntryLink& link) const noexcept;
  std::vector<AccountData> balancesOf(OwnerType ownerType, std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig = std::nullopt) const noexcept;
  std::optional<JournalEntryId> latestJournalEntryOf(std::uint64_t owner, AccountType type, JournalTemplate journalTemplate) const noexcept;

  // Credits player `player`'s available money (any other account: test::fund).
  void fund(std::uint64_t player, Amount amount, const MoneyConfig& moneyConfig = kEur) noexcept;

  ReconcileReport reconcile() noexcept;

private:
  std::uint64_t fundSeq_ = 0;
};

} // namespace ledger::test
