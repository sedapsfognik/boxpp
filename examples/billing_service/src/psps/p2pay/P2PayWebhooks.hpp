#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/models/psps/P2PayDepositWebhook.hpp"
#include "generated/cpp/models/psps/P2PayDepositWebhookData.hpp"
#include "generated/cpp/types/PspTxId.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::psps::p2pay
{

// What P2Pay's deposit webhook reads and records (today's AccountAPI::processP2PayDepositWebhook and
// P2PayPp::processDepositWebhook). The body is JSON {"data": "<JSON text>", "signature": "<base64 DER ECDSA>"};
// P2PayIntegration checks the signature over `data` before anything below runs.

/// The body as the webhook's envelope: a BadRequest when it isn't JSON, Internal when it doesn't read as one.
boxpp::ServiceResult<P2PayDepositWebhook> getWebhook(const std::string& body) noexcept;

/// The envelope's signed `data` text, parsed: Internal when it doesn't read as one.
boxpp::ServiceResult<P2PayDepositWebhookData> getSignedData(const P2PayDepositWebhook& webhook) noexcept;

/// In one transaction with the payment locked: the payment by P2Pay's id (`searchRequestId`), the duplicate
/// check, and the row `status` records: DepositWebhookApprovedByPaymentProvider (credits the stored amount
/// through the ledger), an in-flight row (AwaitFiatSent, AwaitFiatReceived, Dispute) or
/// DepositWebhookDeclinedByPaymentProvider, with the player's BalanceUpdated event for an approval or a
/// decline; `requestBody`, as nlohmann writes it back, is the row's answer. The ledger posting is delivered
/// after the commit. std::nullopt: answered 200.
std::optional<boxpp::ServiceError>
recordDepositCallback(BillingService& billing, const billing_api::PspTxId& searchRequestId, const std::string& status, const std::string& requestBody) noexcept;

} // namespace billing::psps::p2pay
