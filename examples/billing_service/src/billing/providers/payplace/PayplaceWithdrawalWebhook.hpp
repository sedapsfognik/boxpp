#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::payplace
{

/// POST /payplace/withdrawal_webhook: a payout's status (today's processPayplaceWithdrawalWebhook,
/// WithdrawalAPI.cpp:2089-2226, and PayplacePp::processWithdrawalWebhook, PayplacePp.cpp:924-1243). The key is the
/// payout key of the service the body names (payment_card_uah: the card's, mtb_uah: IBAN's), the signature
/// base64(SHA1(key + raw body + key)) in x-signature, checked before anything else is read. Then, with the payment
/// locked: the next row, its balance effect (paid out, or back to the player), the notification and, when paid,
/// the fiscal receipt (IBAN included); the ledger posting is delivered after the commit.
std::optional<BillingFailure> withdrawalWebhook(billing::Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::payplace
