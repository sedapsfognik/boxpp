#include "ledger/templates/Links.hpp"

#include "JournalEntryLinkValidator.hpp"
#include "ledger/core/ExpectValid.hpp"

#include <string>

namespace ledger::templates
{

namespace
{

// A link of `type` from the text of a typed id that fits a LinkRef (a RefId, a uuid, a journal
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

JournalEntryLink paymentTransactionStateLink(const RefId& stateRowId) noexcept
{
  return linkOf(LinkType::PaymentTransactionState, stateRowId.value());
}

JournalEntryLink gameSessionLink(const RefId& tableId) noexcept
{
  return linkOf(LinkType::GameSession, tableId.value());
}

JournalEntryLink gameRoundLink(const RefId& roundId) noexcept
{
  return linkOf(LinkType::GameRound, roundId.value());
}

JournalEntryLink competitionLink(const RefId& tournamentId) noexcept
{
  return linkOf(LinkType::Competition, tournamentId.value());
}

JournalEntryLink aggregatorTxLink(const RefId& aggregatorTxId) noexcept
{
  return linkOf(LinkType::AggregatorTx, aggregatorTxId.value());
}

JournalEntryLink providerTxLink(const RefId& providerTxId) noexcept
{
  return linkOf(LinkType::ProviderTx, providerTxId.value());
}

JournalEntryLink bonusLink(const RefId& bonusId) noexcept
{
  return linkOf(LinkType::Bonus, bonusId.value());
}

JournalEntryLink restoreRunLink(const RefId& restoreRunId) noexcept
{
  return linkOf(LinkType::RestoreRun, restoreRunId.value());
}

JournalEntryLink campaignLink(const RefId& campaignId) noexcept
{
  return linkOf(LinkType::Campaign, campaignId.value());
}

JournalEntryLink journalEntryLink(const JournalEntryId& journalEntryId) noexcept
{
  return linkOf(LinkType::JournalEntry, std::to_string(journalEntryId.value()));
}

} // namespace ledger::templates
