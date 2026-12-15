#pragma once

#include "billing/ledger/LedgerPort.hpp"
#include "billing/storage/BillingStorage.hpp"
#include "generated/cpp/models/core/PostingAnswer.hpp"
#include "generated/cpp/types/OutboxRowId.hpp"

#include <cstdint>
#include <functional>
#include <optional>

namespace billing::ledger
{

// Delivering what billing owes the ledger (ledger_posting, docs/DESIGN.md §5).

/// Posts one outbox row now, right after the transaction that wrote it committed, and records what the
/// ledger did: Posted and Refused end it, Unavailable leaves it for chron/ledger_outbox. A row another
/// worker already delivered answers Posted. A Refused posting is logged as an error: billing allowed
/// something the ledger didn't, which is a bug or a race to look at.
PostingAnswer deliver(const BillingStorage& storage, const LedgerPort& ledger, const billing_api::OutboxRowId& id) noexcept;

/// Posts every pending row of one payment transaction, oldest first, right after the transaction that
/// wrote them committed: the first answer that isn't Posted (a refusal, the ledger down), or Posted.
PostingAnswer deliverFor(const BillingStorage& storage, const LedgerPort& ledger, const boxpp::Uuid& transactionUuid) noexcept;

/// What becomes of a posting the ledger refused, inside the transaction that records the refusal (a
/// withdrawal whose hold the ledger refused is closed: billing/withdrawals/RefusedHold).
using RefusalHandler = std::function<std::optional<boxpp::Failure>(BillingTx& tx, const LedgerPostingData& posting, const PostingAnswer& answer)>;

/// Posts up to `limit` pending rows (chron/ledger_outbox), `onRefused` called for each the ledger
/// refuses. How many it delivered, or why it couldn't read.
boxpp::Outcome<std::uint32_t>
deliverPending(const BillingStorage& storage, const LedgerPort& ledger, std::uint32_t limit, const RefusalHandler& onRefused) noexcept;

} // namespace billing::ledger
