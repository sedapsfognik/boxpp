#pragma once

// The links from a journal entry to something outside the ledger, one builder per LinkType
// (protocol/spec/enums/LinkType.yaml), named after the type: `getGameRoundLink(roundId)`. Each takes the
// typed id it links to, so the link is always valid and the builder returns it.

#include "JournalEntryLink.hpp"
#include "logic/core/ProtocolTypes.hpp"

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::operations
{

// Any link: for the engine and the tests. Operations use the builders below.
JournalEntryLink getLink(LinkType type, const LinkRef& ref) noexcept;
// PaymentTransaction: the payment transaction (a deposit, a withdrawal), by its uuid.
JournalEntryLink getPaymentTransactionLink(const boxpp::Uuid& transactionId) noexcept;
// PaymentTransactionState: the platform's state row of the payment.
JournalEntryLink getPaymentTransactionStateLink(const ExternalRefId& stateRowId) noexcept;
// GameSession: the table (or tournament session) the chips sit on.
JournalEntryLink getGameSessionLink(const ExternalRefId& tableId) noexcept;
// GameRound: a poker hand or a casino round.
JournalEntryLink getGameRoundLink(const ExternalRefId& roundId) noexcept;
// Competition: the tournament.
JournalEntryLink getCompetitionLink(const ExternalRefId& tournamentId) noexcept;
// AggregatorTx: the casino aggregator's transaction (a callback).
JournalEntryLink getAggregatorTxLink(const ExternalRefId& aggregatorTxId) noexcept;
// ProviderTx: the payment provider's own transaction.
JournalEntryLink getProviderTxLink(const ExternalRefId& providerTxId) noexcept;
// Bonus: the casino bonus.
JournalEntryLink getBonusLink(const ExternalRefId& bonusId) noexcept;
// RestoreRun: the maintenance run that restored the money.
JournalEntryLink restoreRunLink(const ExternalRefId& restoreRunId) noexcept;
// Campaign: the promotional campaign.
JournalEntryLink getCampaignLink(const ExternalRefId& campaignId) noexcept;
// JournalEntry: another journal entry this one acts on.
JournalEntryLink getJournalEntryLink(const JournalEntryId& journalEntryId) noexcept;

} // namespace ledger::operations
