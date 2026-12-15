#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/types/Uuid.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::fourbill
{

/// What 4bill's payout webhook does with the uuid it carries, after FourBillIntegration read it from the path
/// (today's processFourBillWithdrawalWebhook,
/// WithdrawalAPI.cpp:1806-1925, and the method's processWithdrawalWebhook, Pix.cpp:605-834, MP.cpp:636-900):
/// the payment's method from its rows, its status asked of 4bill, and the row that status writes, for the
/// approved amount and fee (the latest WithdrawalApprovedByPrm or WithdrawalApprovedByRiskManager row): paid
/// out of pending, returned to the player, queued, or expired. One transaction on the locked payment; the
/// posting delivered after the commit.
std::optional<BillingFailure> recordPayoutStatus(Billing& billing, const boxpp::Uuid& transactionUuid) noexcept;

} // namespace billing::psps::fourbill
