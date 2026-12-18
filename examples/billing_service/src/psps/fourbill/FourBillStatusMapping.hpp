#pragma once

#include "generated/cpp/enums/FourBillStatus.hpp"
#include "generated/cpp/enums/TransactionType.hpp"

#include <cstdint>
#include <optional>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::psps::fourbill
{

// A found 4bill transaction's status (an integer on the wire) as the row each webhook writes
// (Pix.cpp:450-484 and 655-689; the same in MP.cpp).

/// The status a number names, std::nullopt for one 4bill doesn't list (today's Invalid, -1 included).
std::optional<billing_api::FourBillStatus> getStatusOf(std::int64_t code) noexcept;

/// A deposit's next row: Success → DepositWebhookApprovedByPaymentProvider, Failed →
/// DepositRequestedByPlayerFailed, Cancelled → DepositWebhookDeclinedByPaymentProvider, Pending →
/// DepositWebhookAwaitFiatReceived, Expired → DepositLinkExpired. New, Reversed, Authorized and an unknown
/// number are a 400 IncorrectDepositWebhookStatus, with today's texts.
boxpp::ServiceResult<billing_api::TransactionType> getDepositRowType(std::int64_t code) noexcept;

/// A payout's next row: Success → WithdrawalWebhookApprovedByPaymentProvider, Failed and Cancelled →
/// WithdrawalWebhookDeclinedByPaymentProvider, Pending → WithdrawalWebhookQueuedByPaymentProvider, Expired →
/// DepositLinkExpired (sic, kept). The rest a 400 IncorrectWithdrawalWebhookStatus.
boxpp::ServiceResult<billing_api::TransactionType> getWithdrawalRowType(std::int64_t code) noexcept;

} // namespace billing::psps::fourbill
