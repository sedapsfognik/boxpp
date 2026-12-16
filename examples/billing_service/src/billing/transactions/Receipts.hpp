#pragma once

#include "generated/cpp/models/ReceiptRef.hpp"
#include "generated/cpp/types/FiscalReceiptId.hpp"

#include <optional>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

class BillingService;

namespace billing::transactions
{

/// Today's GET /public/transactions/:id/receipt-id (getTransactionReceiptId, GE:761-807): the payment's fiscal
/// receipt id; NotFound "Resource not found" for no such payment, "Receipt not found" for one without a receipt.
/// TODO(billing): today the player's session is checked against the payment's player (403 Forbidden); the path
/// names no player here, so nothing is (the public server's API key aside).
boxpp::ServiceResult<ReceiptRef> receiptId(BillingService& billing, const boxpp::Uuid& uuid) noexcept;

/// Today's POST /private/transactions/:id/receipt (setTransactionReceipt, GE:650-692): names the receipt on every
/// row of the payment; NotFound "Resource not found" for no such payment.
std::optional<boxpp::ServiceError> setReceipt(BillingService& billing, const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept;

} // namespace billing::transactions
