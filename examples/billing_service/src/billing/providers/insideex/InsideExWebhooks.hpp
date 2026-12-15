#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::insideex
{

// InsideEx's callbacks (today's AccountAPI::processInsideEx{Deposit,Withdrawal}Webhook and
// InsideExPp::process{Deposit,Withdrawal}Webhook). The body is today's envelope {"data": "<JSON text>"},
// the text holding {"data": {…}, "signature": "…"}; the signature is checked over `data` before anything
// else is read. Each records one row in one transaction, the payment locked, and delivers its ledger
// posting after the commit. std::nullopt: answered 200.

/// POST /insideex/deposit_webhook.
std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

/// POST /insideex/withdrawal_webhook.
std::optional<BillingFailure> withdrawalWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::insideex
