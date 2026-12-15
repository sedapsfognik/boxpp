#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/events/BalanceUpdated.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/NewLedgerPostingData.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <functional>
#include <optional>

#include <boxpp/service/Outcome.hpp>

namespace billing::payments
{

/// What a new status row owes the ledger, built from the row as stored (it needs its id): one of
/// billing/ledger/LedgerRequests, or nothing.
using LedgerEffect = std::function<std::optional<NewLedgerPostingData>(const PaymentTransactionData& row)>;

/// Appends one status row of a payment, in the caller's transaction (today's
/// BalanceController::updateBalance + saveTransaction): the row, its PaymentTransactionRecorded
/// event, and the ledger posting `effect` gives (when it gives one), all or nothing. The caller
/// delivers the posting once its transaction commits (ledger::deliverFor). The returned row is as
/// stored.
boxpp::Outcome<PaymentTransactionData>
record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row, const LedgerEffect& effect) noexcept;

/// The same without a balance effect (today's saveTransaction alone).
boxpp::Outcome<PaymentTransactionData> record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept;

} // namespace billing::payments
