#include "support/CheckedReads.hpp"

#include "logic/core/AsCents.hpp"
#include "support/ExpectRead.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/TestValues.hpp"

#include <gtest/gtest.h>

namespace ledger::test
{

Cents CheckedReads::getBalance(const Account& account) const noexcept
{
  return expectRead(ledger.getBalanceOf(account), asCents(0));
}

std::optional<AccountData> CheckedReads::getAccount(const Account& account) const noexcept
{
  return expectRead(ledger.getAccount(account));
}

std::optional<JournalEntryData> CheckedReads::getJournalEntry(const JournalEntryId& id) const noexcept
{
  return expectRead(ledger.getJournalEntry(id));
}

std::optional<JournalEntryData> CheckedReads::getJournalEntry(const PostingOutcome& outcome) const noexcept
{
  EXPECT_TRUE(outcome.journal_entry_id().has_value()) << "no journal entry: " << ledger_api::toStringStd(outcome.result()) << " " << refusalWords(outcome);
  return outcome.journal_entry_id() ? getJournalEntry(*outcome.journal_entry_id()) : std::nullopt;
}

std::vector<JournalEntryData> CheckedReads::getJournalEntriesByLink(const JournalEntryLink& link) const noexcept
{
  return expectRead(ledger.getJournalEntriesByLink(link));
}

std::vector<AccountData>
CheckedReads::getBalances(const OwnerType ownerType, const std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig) const noexcept
{
  return expectRead(ledger.getBalances(ownerType, strong<OwnerId>(owner), moneyConfig));
}

std::optional<JournalEntryId>
CheckedReads::getLatestJournalEntry(const std::uint64_t owner, const AccountType type, const LedgerOperation ledgerOperation) const noexcept
{
  return expectRead(ledger.getLatestJournalEntry(strong<OwnerId>(owner), type, ledgerOperation));
}

} // namespace ledger::test
