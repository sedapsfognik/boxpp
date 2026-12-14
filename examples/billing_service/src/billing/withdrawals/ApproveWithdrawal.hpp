#pragma once

#include "billing/app/Billing.hpp"
#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/ProviderAnswer.hpp"
#include "generated/cpp/models/requests/WithdrawalApprove.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <optional>
#include <string>

namespace billing::withdrawals
{

// Approving a withdrawal and paying it out (PRM, FinDir, Admin; the Risk Manager's APPROVED).

/// The approval after the payment's latest row `latest` (locked by the caller): the transition to
/// WithdrawalApprovedByPrm, the original request row and the request it keeps, the approval row (the
/// latest row's amount and fee, `response` as its response), then finalizeWithdrawalApproval. The caller
/// delivers the postings after its commit.
Outcome<ProviderAnswer> approveLocked(BillingTx& tx,
                                      const Billing& billing,
                                      const PaymentTransactionData& latest,
                                      const std::string& response,
                                      const std::optional<bool>& failFundsConversion,
                                      const std::optional<bool>& failWithdrawalPreparation) noexcept;

/// PRM approves a withdrawal (today's approveWithdrawalByPrmV2, WithdrawalAPI.cpp:1688-1804): the
/// approver's IP rule, the payment locked, approveLocked with the plain comment as the response, the
/// postings delivered; the provider's answer.
Outcome<ProviderAnswer> approveWithdrawal(const Billing& billing, const WithdrawalApprove& request) noexcept;

} // namespace billing::withdrawals
