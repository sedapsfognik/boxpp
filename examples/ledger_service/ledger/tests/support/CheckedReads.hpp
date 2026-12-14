#pragma once

#include "Account.hpp"
#include "AccountData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryLink.hpp"
#include "MoneyConfig.hpp"
#include "PostingOutcome.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/engine/Ledger.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace ledger::test
{

// The ledger's reads, checked (a failed read fails the test): what the tests compare.
struct CheckedReads
{
  const Ledger& ledger;

  Amount balance(const Account& account) const noexcept;
  std::optional<AccountData> account(const Account& account) const noexcept;
  std::optional<JournalEntryData> journalEntry(const JournalEntryId& id) const noexcept;
  // The journal entry a posting wrote (or found: AlreadyPosted), or a failed expectation and nullopt
  // when it has none.
  std::optional<JournalEntryData> journalEntry(const PostingOutcome& outcome) const noexcept;
  std::vector<JournalEntryData> journalEntriesByLink(const JournalEntryLink& link) const noexcept;
  std::vector<AccountData> balancesOf(OwnerType ownerType, std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig = std::nullopt) const noexcept;
  std::optional<JournalEntryId> latestJournalEntryOf(std::uint64_t owner, AccountType type, JournalTemplate journalTemplate) const noexcept;
};

} // namespace ledger::test
