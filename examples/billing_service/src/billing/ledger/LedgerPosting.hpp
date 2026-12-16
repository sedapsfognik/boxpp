#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/boxpp/Failure.hpp"

#include <functional>
#include <optional>

namespace billing::ledger
{

/// A ledger operation billing owes for a status row (billing/ledger/LedgerRequests): written, in the
/// transaction `tx` that records the row, as an at-least-once call to the ledger's admin server
/// (tx.ledgerAtLeastOnce(payment), docs/proposals/OUTBOX.md), delivered once that transaction commits. Its
/// failure is the write's. Empty: the row moves no money.
using LedgerPosting = std::function<std::optional<boxpp::Failure>(BillingTx& tx)>;

} // namespace billing::ledger
