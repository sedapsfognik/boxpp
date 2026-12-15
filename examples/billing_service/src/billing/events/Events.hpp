#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/events/BalanceUpdated.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <optional>
#include <string>

namespace billing::events
{

// billing's events, written to event_outbox in the caller's transaction and published on RabbitMQ
// `events` by chron/event_outbox (today's event_outbox and its in-memory notifications).

/// A payment transaction's new status row (today's PlayerTransaction outbox event).
std::optional<BillingFailure> rowRecorded(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept;

/// The player's balance changed (today's BalanceUpdatedNotification, which the game server drained).
std::optional<BillingFailure> balanceUpdated(BillingTx& tx, const BillingSettings& settings, const BalanceUpdated& event) noexcept;

/// A fiscal receipt to issue (today's push to rabbitmq.fiscal_processor_service_requests_queue), its
/// request as JSON text.
std::optional<BillingFailure> fiscalReceiptRequested(BillingTx& tx, const BillingSettings& settings, const std::string& requestJson) noexcept;

} // namespace billing::events
