#pragma once

#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/psps/PayplaceInvoice.hpp"

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::payplace
{

/// What POST /payplace/withdrawal_webhook records once PayplaceIntegration has checked its signature and read the
/// invoice (today's PayplacePp::processWithdrawalWebhook from the uuid lookup on, PayplacePp.cpp:937-1243): with the
/// payment its reference_id names locked, the next row of provider `psp`, its balance effect (paid out, or back to
/// the player), the notification and, when paid, the fiscal receipt (IBAN included); `document` is the body as
/// JSON, `rawBody` stored as the row's response. The ledger posting is delivered after the commit. std::nullopt:
/// answered 200; a failed conversion is answered after its row is committed.
std::optional<BillingFailure> recordPayoutCallback(
  billing::Billing& billing, billing_api::PspId psp, const PayplaceInvoice& invoice, const nlohmann::json& document, const std::string& rawBody) noexcept;

} // namespace billing::psps::payplace
