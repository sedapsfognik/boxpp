#include "logic/operations/Links.hpp"

#include "JournalEntryLinkValidator.hpp"
#include "logic/core/ExpectValid.hpp"

#include <string>

namespace ledger::operations
{

namespace
{

// A link of `type` from the text of a typed id that fits a LinkRef (a ExternalRefId, a uuid, a journal
// entry's id: never empty, never longer than 128).
JournalEntryLink getLinkOf(const LinkType type, const std::string& text) noexcept
{
  return getLink(type, expectValid(LinkRef::create(text), "a link ref"));
}

} // namespace

JournalEntryLink getLink(const LinkType type, const LinkRef& ref) noexcept
{
  return expectValid(JournalEntryLinkValidator::create({
                       .type_id = type,
                       .ref     = ref,
                     }),
                     "a link");
}

JournalEntryLink getPaymentTransactionLink(const boxpp::Uuid& transactionId) noexcept
{
  return getLinkOf(LinkType::PaymentTransaction, transactionId.value());
}

JournalEntryLink getPaymentTransactionStateLink(const ExternalRefId& stateRowId) noexcept
{
  return getLinkOf(LinkType::PaymentTransactionState, stateRowId.value());
}

JournalEntryLink getGameSessionLink(const ExternalRefId& tableId) noexcept
{
  return getLinkOf(LinkType::GameSession, tableId.value());
}

JournalEntryLink getGameRoundLink(const ExternalRefId& roundId) noexcept
{
  return getLinkOf(LinkType::GameRound, roundId.value());
}

JournalEntryLink getCompetitionLink(const ExternalRefId& tournamentId) noexcept
{
  return getLinkOf(LinkType::Competition, tournamentId.value());
}

JournalEntryLink getAggregatorTxLink(const ExternalRefId& aggregatorTxId) noexcept
{
  return getLinkOf(LinkType::AggregatorTx, aggregatorTxId.value());
}

JournalEntryLink getProviderTxLink(const ExternalRefId& providerTxId) noexcept
{
  return getLinkOf(LinkType::ProviderTx, providerTxId.value());
}

JournalEntryLink getBonusLink(const ExternalRefId& bonusId) noexcept
{
  return getLinkOf(LinkType::Bonus, bonusId.value());
}

JournalEntryLink restoreRunLink(const ExternalRefId& restoreRunId) noexcept
{
  return getLinkOf(LinkType::RestoreRun, restoreRunId.value());
}

JournalEntryLink getCampaignLink(const ExternalRefId& campaignId) noexcept
{
  return getLinkOf(LinkType::Campaign, campaignId.value());
}

JournalEntryLink getJournalEntryLink(const JournalEntryId& journalEntryId) noexcept
{
  return getLinkOf(LinkType::JournalEntry, journalEntryId.toString());
}

} // namespace ledger::operations
