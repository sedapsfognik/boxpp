#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/OutboxStatus.hpp"
#include "generated/cpp/models/storage/EventOutboxData.hpp"
#include "generated/cpp/models/storage/LedgerPostingData.hpp"
#include "generated/cpp/models/storage/NewEventOutboxData.hpp"
#include "generated/cpp/models/storage/NewLedgerPostingData.hpp"
#include "generated/cpp/types/OutboxRowId.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/types/Uuid.hpp>

namespace billing::storage
{

// ledger_posting and event_outbox: what billing owes the ledger and RabbitMQ, written in the same
// transaction as the status row that causes it (docs/DESIGN.md §5).

Outcome<billing_api::OutboxRowId> addLedgerPosting(BillingTx& tx, const NewLedgerPostingData& posting) noexcept;

/// One posting by id, locked for its delivery (the handler that wrote it posts it right after).
Outcome<std::optional<LedgerPostingData>> ledgerPostingLocked(BillingTx& tx, const billing_api::OutboxRowId& id) noexcept;

/// Up to `limit` pending postings, oldest first, locked and skipped by every other worker (FOR UPDATE
/// SKIP LOCKED): two replicas never post the same one at once.
Outcome<std::vector<LedgerPostingData>> pendingLedgerPostings(BillingTx& tx, std::uint32_t limit) noexcept;

std::optional<BillingFailure>
markLedgerPosting(BillingTx& tx, const billing_api::OutboxRowId& id, billing_api::OutboxStatus status, const std::optional<std::string>& error) noexcept;

/// The ids of the pending postings of one payment transaction, oldest first (delivered right after
/// the transaction that wrote them commits).
Outcome<std::vector<billing_api::OutboxRowId>> pendingLedgerPostingIds(BillingTx& tx, const boxpp::Uuid& transactionUuid) noexcept;

Outcome<billing_api::OutboxRowId> addEvent(BillingTx& tx, const NewEventOutboxData& event) noexcept;

Outcome<std::vector<EventOutboxData>> pendingEvents(BillingTx& tx, std::uint32_t limit) noexcept;

std::optional<BillingFailure>
markEvent(BillingTx& tx, const billing_api::OutboxRowId& id, billing_api::OutboxStatus status, const std::optional<std::string>& error) noexcept;

} // namespace billing::storage
