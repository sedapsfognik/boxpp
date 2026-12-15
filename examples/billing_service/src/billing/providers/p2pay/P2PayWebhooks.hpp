#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::p2pay
{

// P2Pay's webhooks (today's AccountAPI::processP2PayDepositWebhook and P2PayPp::processDepositWebhook).

/// POST /p2pay/deposit_webhook (today's POST /public/p2pay/deposit_webhook), JSON {"data": "<JSON text>",
/// "signature": "<base64 DER ECDSA>"}. The signature over `data` first; then, in one transaction with the
/// payment locked: the payment by P2Pay's id (searchRequestId), the duplicate check, and the row the status
/// records: DepositWebhookApprovedByPaymentProvider (credits the stored amount through the ledger), an
/// in-flight row (AwaitFiatSent, AwaitFiatReceived, Dispute) or DepositWebhookDeclinedByPaymentProvider,
/// with the player's BalanceUpdated event for an approval or a decline. The ledger posting is delivered
/// after the commit. std::nullopt: answered 200.
std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::p2pay
