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

/// POST /payplace/deposit_webhook: an invoice's status (today's processPayplaceDepositWebhook,
/// DepositAPI.cpp:1703-1920, and PayplacePp::processDepositWebhook, PayplacePp.cpp:388-826). The key is the
/// payin key of the service the body names (IBAN's, or the card's for card, Apple Pay and Google Pay), the
/// signature base64(SHA1(key + raw body + key)) in x-signature, checked before anything else is read. Then,
/// with the payment locked: the next row, its balance effect, the player's notification and, for a card or
/// wallet deposit, its fiscal receipt; the ledger posting is delivered after the commit.
std::optional<BillingFailure> depositWebhook(billing::Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::payplace
