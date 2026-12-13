#include "support/Reads.hpp"

#include "support/LedgerAnswers.hpp"
#include "support/Read.hpp"
#include "support/TestValues.hpp"

#include <gtest/gtest.h>

namespace ledger::test
{

Amount Reads::balance(const Account& account) const noexcept
{
  return read(ledger.balanceOf(account));
}

std::optional<AccountData> Reads::account(const Account& account) const noexcept
{
  return read(ledger.account(account));
}

std::optional<JournalEntryData> Reads::journalEntry(const JournalEntryId& id) const noexcept
{
  return read(ledger.journalEntry(id));
}

std::optional<JournalEntryData> Reads::journalEntry(const PostingOutcome& outcome) const noexcept
{
  EXPECT_TRUE(outcome.journal_entry_id().has_value()) << "no journal entry: " << ledger_api::toStringStd(outcome.result()) << " " << words(outcome);
  return outcome.journal_entry_id() ? journalEntry(*outcome.journal_entry_id()) : std::nullopt;
}

std::vector<JournalEntryData> Reads::journalEntriesByLink(const JournalEntryLink& link) const noexcept
{
  return read(ledger.journalEntriesByLink(link));
}

std::vector<AccountData> Reads::balancesOf(const OwnerType ownerType, const std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig) const noexcept
{
  return read(ledger.balancesOf(ownerType, strong<OwnerId>(owner), moneyConfig));
}

std::optional<JournalEntryId>
Reads::latestJournalEntryOf(const std::uint64_t owner, const AccountType type, const JournalTemplate journalTemplate) const noexcept
{
  return read(ledger.latestJournalEntryOf(strong<OwnerId>(owner), type, journalTemplate));
}

} // namespace ledger::test
