#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::payplace
{

/// One run of the card pre-auth job (today's PayplaceCardPp::process tick, PayplaceCardPp.cpp:42-285; payplace.md §4.1),
/// chron/payplace_preauth every 15 s: for each deposit whose latest row is DepositWebhookAuthPending (PayplaceCard,
/// PayplaceAppleGooglePay), GET its invoice with the card payin account; an authorized hold whose card KYC verified is
/// captured (DepositWebhookAuthorized), one whose card it didn't is voided and held for a PRM
/// (DepositRefundedByPrmNonVerifiedCard); a voided or failed one is declined. Payplace's processed callback credits a
/// captured deposit later. One deposit's failure is logged and it is tried again next run. A BillingFailure only when the
/// pending deposits can't be read.
/// TODO(billing): today the job runs in every API process with no lock across them (N15); here chron runs in the one
/// instance with base.chron_enabled, and each row is written with the payment locked.
std::optional<BillingFailure> runPreauth(billing::Billing& billing) noexcept;

} // namespace billing::providers::payplace
