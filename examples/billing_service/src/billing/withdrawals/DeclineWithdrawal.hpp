#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/TerminalDecision.hpp"
#include "generated/cpp/models/requests/WithdrawalDecision.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <string>

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::withdrawals
{

// Declining a withdrawal: today a confiscation (pending − amount, nothing returned); the ledger withholds
// the money instead (WithdrawalWithheld: still the player's, unplayable; ledger COMPATIBILITY.md).

/// Today's finalizeWithdrawalDecline (WithdrawalAPI.cpp:1218-1234), inside the caller's transaction, which
/// locked the payment and checked the transition: the WithdrawalDeclinedByPrm row after `latest` (its
/// amount, no fee, `response` as its response) and the WithdrawalWithheld posting of that amount under
/// `reason`. No BalanceUpdated notice, as today.
boxpp::ServiceResult<PaymentTransactionData> recordDecline(BillingTx& tx,
                                                           const BillingSettings& settings,
                                                           const PaymentTransactionData& latest,
                                                           billing_api::UpdateBalanceReason reason,
                                                           const std::string& response) noexcept;

/// PRM declines a withdrawal (today's declineWithdrawalByPrm, WithdrawalAPI.cpp:2228-2308): locks the
/// payment, checks the transition, recordDecline with the comment, delivers the posting; {"terminal": true}.
boxpp::ServiceResult<TerminalDecision> declineWithdrawal(const BillingService& billing, const WithdrawalDecision& request) noexcept;

} // namespace billing::withdrawals
