#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/PspAnswer.hpp"
#include "generated/cpp/models/requests/WithdrawalApprove.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::withdrawals
{

// Approving a withdrawal and paying it out (PRM, FinDir, Admin; the Risk Manager's APPROVED).

/// The approval after the payment's latest row `latest` (locked by the caller): the transition to
/// WithdrawalApprovedByPrm, the original request row and the request it keeps, the approval row (the
/// latest row's amount and fee, `response` as its response), then finalizeWithdrawalApproval. The caller
/// delivers the postings after its commit.
boxpp::ServiceResult<PspAnswer> approveLocked(BillingTx& tx,
                                              const BillingService& billing,
                                              const PaymentTransactionData& latest,
                                              const std::string& response,
                                              const std::optional<bool>& failFundsConversion,
                                              const std::optional<bool>& failWithdrawalPreparation) noexcept;

/// PRM approves a withdrawal (today's approveWithdrawalByPrmV2, WithdrawalAPI.cpp:1688-1804): the
/// approver's IP rule, the payment locked, approveLocked with the plain comment as the response, the
/// postings delivered; the provider's answer.
boxpp::ServiceResult<PspAnswer> approveWithdrawal(const BillingService& billing, const WithdrawalApprove& request) noexcept;

} // namespace billing::withdrawals
