#pragma once

#include "billing/payments/Recorder.hpp"
#include "generated/cpp/models/events/BalanceUpdated.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/types/Cents.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"
#include "generated/cpp/types/ManagerComment.hpp"
#include "generated/cpp/types/PspTxId.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::psps::payplace
{

// What Payplace's flows write: its status rows (today's BalanceController::updateBalance calls) and the
// player's balance notifications (today's notifyBalanceUpdated), in the caller's transaction.

/// Cents from minor units (any value is one).
billing_api::Cents getCentsOf(std::int64_t cents) noexcept;

/// A fee or a tax: a negative amount is stored as 0. TODO(billing): today's columns take a negative fee as
/// is (only a callback's `fee` could be one); kept as 0 here, CentsOrZero refuses less.
billing_api::CentsOrZero getZeroOrMore(std::int64_t cents) noexcept;

/// Payplace's invoice id as a row's provider transaction id; none for an empty or missing one (today '').
std::optional<billing_api::PspTxId> getInvoiceId(const std::optional<std::string>& id) noexcept;

/// A row's commentary; none for none, longer text cut to the column's 4096 characters.
std::optional<billing_api::ManagerComment> getComment(const std::optional<std::string>& text) noexcept;

/// Appends the row the fields make, with its balance effect (none when `effect` is empty).
boxpp::ServiceResult<PaymentTransactionData>
appendRow(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData::Fields& fields, const payments::LedgerEffect& effect) noexcept;

/// Tells the player's apps their balance changed (events::balanceUpdated).
std::optional<boxpp::ServiceError> notifyBalance(BillingTx& tx, const BillingSettings& settings, const BalanceUpdated::Fields& event) noexcept;

} // namespace billing::psps::payplace
