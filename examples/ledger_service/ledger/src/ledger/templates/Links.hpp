#pragma once

// The links from a journal entry to something outside the ledger, one builder per LinkType
// (protocol/spec/enums/LinkType.yaml), named after the type: `gameRoundLink(roundId)`. Each takes the
// typed id it links to, so the link is always valid and the builder returns it.

#include "JournalEntryLink.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::templates
{

// Any link: for the engine and the tests. Templates use the builders below.
JournalEntryLink link(LinkType type, const LinkRef& ref) noexcept;
// PaymentTransaction: the payment transaction (a deposit, a withdrawal), by its uuid.
JournalEntryLink paymentTransactionLink(const boxpp::Uuid& transactionId) noexcept;
// PaymentTransactionState: the platform's state row of the payment.
JournalEntryLink paymentTransactionStateLink(const RefId& stateRowId) noexcept;
// GameSession: the table (or tournament session) the chips sit on.
JournalEntryLink gameSessionLink(const RefId& tableId) noexcept;
// GameRound: a poker hand or a casino round.
JournalEntryLink gameRoundLink(const RefId& roundId) noexcept;
// Competition: the tournament.
JournalEntryLink competitionLink(const RefId& tournamentId) noexcept;
// AggregatorTx: the casino aggregator's transaction (a callback).
JournalEntryLink aggregatorTxLink(const RefId& aggregatorTxId) noexcept;
// ProviderTx: the payment provider's own transaction.
JournalEntryLink providerTxLink(const RefId& providerTxId) noexcept;
// Bonus: the casino bonus.
JournalEntryLink bonusLink(const RefId& bonusId) noexcept;
// RestoreRun: the maintenance run that restored the money.
JournalEntryLink restoreRunLink(const RefId& restoreRunId) noexcept;
// Campaign: the promotional campaign.
JournalEntryLink campaignLink(const RefId& campaignId) noexcept;
// JournalEntry: another journal entry this one acts on.
JournalEntryLink journalEntryLink(const JournalEntryId& journalEntryId) noexcept;

} // namespace ledger::templates
