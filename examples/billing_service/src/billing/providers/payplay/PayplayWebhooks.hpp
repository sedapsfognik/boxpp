#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::payplay
{

// Payplay's callbacks (today's AccountAPI::processPayplay{Deposit,Withdrawal}Webhook and
// PayplayPp::process{Deposit,Withdrawal}Webhook). The body is JSON {"transaction": {…}, "event_type": …},
// signed in the header Signature (PayplaySignature, a key per direction), checked before anything else is
// read. Each records one row in one transaction, the payment locked, and delivers its ledger posting after
// the commit. std::nullopt: answered 200; a BillingFailure after a committed row is answered as today's 500.

/// POST /payplay/deposit_webhook.
std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

/// POST /payplay/withdrawal_webhook.
std::optional<BillingFailure> withdrawalWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::payplay
