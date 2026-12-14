#include "support/CheckedReads.hpp"

#include "ledger/core/AsCents.hpp"
#include "support/ExpectRead.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/TestValues.hpp"

#include <gtest/gtest.h>

namespace ledger::test
{

Cents CheckedReads::balance(const Account& account) const noexcept
{
  return expectRead(ledger.balanceOf(account), asCents(0));
}

std::optional<AccountData> CheckedReads::account(const Account& account) const noexcept
{
  return expectRead(ledger.account(account));
}

std::optional<JournalEntryData> CheckedReads::journalEntry(const JournalEntryId& id) const noexcept
{
  return expectRead(ledger.journalEntry(id));
}

std::optional<JournalEntryData> CheckedReads::journalEntry(const PostingOutcome& outcome) const noexcept
{
  EXPECT_TRUE(outcome.journal_entry_id().has_value()) << "no journal entry: " << ledger_api::toStringStd(outcome.result()) << " " << refusalWords(outcome);
  return outcome.journal_entry_id() ? journalEntry(*outcome.journal_entry_id()) : std::nullopt;
}

std::vector<JournalEntryData> CheckedReads::journalEntriesByLink(const JournalEntryLink& link) const noexcept
{
  return expectRead(ledger.journalEntriesByLink(link));
}

std::vector<AccountData>
CheckedReads::balancesOf(const OwnerType ownerType, const std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig) const noexcept
{
  return expectRead(ledger.balancesOf(ownerType, strong<OwnerId>(owner), moneyConfig));
}

std::optional<JournalEntryId>
CheckedReads::latestJournalEntryOf(const std::uint64_t owner, const AccountType type, const LedgerOperation ledgerOperation) const noexcept
{
  return expectRead(ledger.latestJournalEntryOf(strong<OwnerId>(owner), type, ledgerOperation));
}

} // namespace ledger::test
