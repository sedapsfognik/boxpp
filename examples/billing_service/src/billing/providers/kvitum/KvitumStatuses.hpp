#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

#include <string_view>

namespace billing::providers::kvitum
{

/// The row a callback's `status` records (KvitumPp.cpp:128-130): `success` (KvitumPaymentStatus) is
/// DepositWebhookApprovedByPaymentProvider; anything else, an empty status included, is
/// DepositWebhookDeclinedByPaymentProvider. TODO(billing): an intermediate Kvitum status would decline the
/// deposit, and a later `success` still credits it (bug 15); kept.
billing_api::TransactionType depositRowType(std::string_view status) noexcept;

} // namespace billing::providers::kvitum
