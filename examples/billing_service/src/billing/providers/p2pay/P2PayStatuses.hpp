#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

#include <string_view>

namespace billing::providers::p2pay
{

/// The row a webhook's `status` records (P2PayPp.cpp:331-349): DONE (P2PayStatus) is
/// DepositWebhookApprovedByPaymentProvider; AWAIT_FIAT_SENT, AWAIT_FIAT_RECEIVED and DISPUTE their own
/// in-flight rows (30, 31, 32); anything else, an empty status included, DepositWebhookDeclinedByPaymentProvider.
/// TODO(billing): any status may follow any other, and DONE after a decline credits (bug 5); kept.
billing_api::TransactionType depositRowType(std::string_view status) noexcept;

} // namespace billing::providers::p2pay
