#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/types/FiscalReceiptId.hpp"
#include "generated/cpp/types/PaymentTransactionRowId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PspTxId.hpp"

#include <chrono>
#include <optional>
#include <vector>

#include <boxpp/types/Uuid.hpp>

namespace billing::storage
{

// payment_transaction: the payments' history. A deposit or a withdrawal is a uuid with append-only
// rows; its status is the latest row's type (today's `transaction`, payments only).

/// Appends a status row and returns it as stored (its id and time).
Outcome<PaymentTransactionData> appendRow(BillingTx& tx, const NewPaymentTransactionData& row) noexcept;

/// The uuid's latest row, std::nullopt when it has none.
Outcome<std::optional<PaymentTransactionData>> latestRow(BillingTx& tx, const boxpp::Uuid& uuid) noexcept;

/// The same, with every row of the uuid locked until the transaction ends (SELECT … FOR UPDATE), so
/// two webhooks or a webhook and a manager can't both act on the same status: whoever comes second
/// sees the first one's row. TODO(billing): today's code reads without a lock (bug B9); this is the
/// one behaviour change of the storage, and it only serialises what was a race.
Outcome<std::optional<PaymentTransactionData>> latestRowLocked(BillingTx& tx, const boxpp::Uuid& uuid) noexcept;

/// The latest row carrying the provider's own id (any provider), unlocked: how a webhook that names only
/// the provider's id finds its payment (P2Pay's searchRequestId). Lock the payment after with
/// latestRowLocked.
Outcome<std::optional<PaymentTransactionData>> latestRowByPspTxId(BillingTx& tx, const billing_api::PspTxId& pspTxId) noexcept;

/// Every row of the uuid, oldest first.
Outcome<std::vector<PaymentTransactionData>> history(BillingTx& tx, const boxpp::Uuid& uuid) noexcept;

/// One row by its id.
Outcome<std::optional<PaymentTransactionData>> rowById(BillingTx& tx, const billing_api::PaymentTransactionRowId& id) noexcept;

/// The uuid's first row of `type` (the original request), std::nullopt when it has none.
Outcome<std::optional<PaymentTransactionData>> firstRowOfType(BillingTx& tx, const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept;

/// The uuid's latest row of `type`.
Outcome<std::optional<PaymentTransactionData>> latestRowOfType(BillingTx& tx, const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept;

/// Every row of a player with one of `types`, created at or after `since` (all when empty), newest first.
Outcome<std::vector<PaymentTransactionData>> playerRows(BillingTx& tx,
                                                        const billing_api::PlayerId& player,
                                                        const std::vector<billing_api::TransactionType>& types,
                                                        std::optional<std::chrono::system_clock::time_point> since) noexcept;

/// Every player row (all their payments), oldest first: reports group them by uuid.
Outcome<std::vector<PaymentTransactionData>> allPlayerRows(BillingTx& tx, const billing_api::PlayerId& player) noexcept;

/// Names a payment's fiscal receipt on every row of its uuid; how many rows it set.
Outcome<std::uint64_t> setReceipt(BillingTx& tx, const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept;

/// The latest rows, one per uuid, of every payment whose latest row has one of `types` (the pending
/// deposits of the global limits, the withdrawals waiting for approval).
Outcome<std::vector<PaymentTransactionData>> latestRowsWithTypes(BillingTx& tx, const std::vector<billing_api::TransactionType>& types) noexcept;

} // namespace billing::storage
