#pragma once

#include "Account.hpp"
#include "AccountData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryLink.hpp"
#include "MoneyConfig.hpp"
#include "PostingOutcome.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "storage/engine/Ledger.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace ledger::test
{

// The ledger's reads, checked (a failed read fails the test): what the tests compare.
struct CheckedReads
{
  Cents getBalance(const Account& account) const noexcept;
  std::optional<AccountData> getAccount(const Account& account) const noexcept;
  std::optional<JournalEntryData> getJournalEntry(const JournalEntryId& id) const noexcept;
  // The journal entry a posting wrote (or found: AlreadyPosted), or a failed expectation and nullopt
  // when it has none.
  std::optional<JournalEntryData> getJournalEntry(const PostingOutcome& outcome) const noexcept;
  std::vector<JournalEntryData> getJournalEntriesByLink(const JournalEntryLink& link) const noexcept;
  std::vector<AccountData> getBalances(OwnerType ownerType, std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig = std::nullopt) const noexcept;
  std::optional<JournalEntryId> getLatestJournalEntry(std::uint64_t owner, AccountType type, LedgerOperation ledgerOperation) const noexcept;

  const Ledger& ledger;
};

} // namespace ledger::test
