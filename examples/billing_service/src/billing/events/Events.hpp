#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/events/BalanceUpdated.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::events
{

// billing's events, published on RabbitMQ `events` at least once (tx.eventsAtLeastOnce(),
// docs/proposals/OUTBOX.md): written in the caller's transaction, published by boxpp right after it
// commits and again until RabbitMQ takes them (today's event_outbox and its in-memory notifications).

/// A payment transaction's new status row (today's PlayerTransaction outbox event).
std::optional<boxpp::ServiceError> rowRecorded(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept;

/// The player's balance changed (today's BalanceUpdatedNotification, which the game server drained).
std::optional<boxpp::ServiceError> balanceUpdated(BillingTx& tx, const BillingSettings& settings, const BalanceUpdated& event) noexcept;

/// A fiscal receipt to issue (today's push to rabbitmq.fiscal_processor_service_requests_queue), its
/// request as JSON text.
std::optional<boxpp::ServiceError> fiscalReceiptRequested(BillingTx& tx, const BillingSettings& settings, const std::string& requestJson) noexcept;

} // namespace billing::events
