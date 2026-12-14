#include "ledger/operations/Links.hpp"

#include "JournalEntryLinkValidator.hpp"
#include "ledger/core/ExpectValid.hpp"

#include <string>

namespace ledger::operations
{

namespace
{

// A link of `type` from the text of a typed id that fits a LinkRef (a ExternalRefId, a uuid, a journal
// entry's id: never empty, never longer than 128).
JournalEntryLink linkOf(const LinkType type, const std::string& text) noexcept
{
  return link(type, expectValid(LinkRef::create(text), "a link ref"));
}

} // namespace

JournalEntryLink link(const LinkType type, const LinkRef& ref) noexcept
{
  return expectValid(JournalEntryLinkValidator::create({
                       .type_id = type,
                       .ref     = ref,
                     }),
                     "a link");
}

JournalEntryLink paymentTransactionLink(const boxpp::Uuid& transactionId) noexcept
{
  return linkOf(LinkType::PaymentTransaction, transactionId.value());
}

JournalEntryLink paymentTransactionStateLink(const ExternalRefId& stateRowId) noexcept
{
  return linkOf(LinkType::PaymentTransactionState, stateRowId.value());
}

JournalEntryLink gameSessionLink(const ExternalRefId& tableId) noexcept
{
  return linkOf(LinkType::GameSession, tableId.value());
}

JournalEntryLink gameRoundLink(const ExternalRefId& roundId) noexcept
{
  return linkOf(LinkType::GameRound, roundId.value());
}

JournalEntryLink competitionLink(const ExternalRefId& tournamentId) noexcept
{
  return linkOf(LinkType::Competition, tournamentId.value());
}

JournalEntryLink aggregatorTxLink(const ExternalRefId& aggregatorTxId) noexcept
{
  return linkOf(LinkType::AggregatorTx, aggregatorTxId.value());
}

JournalEntryLink providerTxLink(const ExternalRefId& providerTxId) noexcept
{
  return linkOf(LinkType::ProviderTx, providerTxId.value());
}

JournalEntryLink bonusLink(const ExternalRefId& bonusId) noexcept
{
  return linkOf(LinkType::Bonus, bonusId.value());
}

JournalEntryLink restoreRunLink(const ExternalRefId& restoreRunId) noexcept
{
  return linkOf(LinkType::RestoreRun, restoreRunId.value());
}

JournalEntryLink campaignLink(const ExternalRefId& campaignId) noexcept
{
  return linkOf(LinkType::Campaign, campaignId.value());
}

JournalEntryLink journalEntryLink(const JournalEntryId& journalEntryId) noexcept
{
  return linkOf(LinkType::JournalEntry, journalEntryId.toString());
}

} // namespace ledger::operations
