#pragma once

#include "billing/ledger/LedgerRequests.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/events/BalanceUpdated.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <functional>
#include <optional>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::payments
{

/// What a new status row owes the ledger, built from the row as stored (it needs its id): one of
/// billing/ledger/LedgerRequests, or an empty posting.
using LedgerEffect = std::function<ledger::LedgerPosting(const PaymentTransactionData& row)>;

/// Appends one status row of a payment, in the caller's transaction (today's
/// BalanceController::updateBalance + saveTransaction): the row, its PaymentTransactionRecorded
/// event, and the ledger posting `effect` gives (when it gives one), all or nothing. The posting and
/// the event are at-least-once calls (docs/proposals/OUTBOX.md): boxpp delivers them right after the
/// transaction commits, and again until they are delivered or refused. The returned row is as stored.
boxpp::ServiceResult<PaymentTransactionData>
record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row, const LedgerEffect& effect) noexcept;

/// The same without a balance effect (today's saveTransaction alone).
boxpp::ServiceResult<PaymentTransactionData> record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept;

} // namespace billing::payments
