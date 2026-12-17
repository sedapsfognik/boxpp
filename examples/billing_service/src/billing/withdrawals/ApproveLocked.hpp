#pragma once

#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/models/PspAnswer.hpp"
#include "generated/cpp/models/requests/WithdrawalApprove.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "psps/PspIntegration.hpp"
#include "storage/BillingTx.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

// Approving a withdrawal and paying it out (PRM, FinDir, Admin; the Risk Manager's APPROVED).

/// The approval after the payment's latest row `latest` (locked by the caller): the transition to
/// WithdrawalApprovedByPrm, the original request row and the request it keeps, the approval row (the
/// latest row's amount and fee, `response` as its response), then finalizeWithdrawalApproval. The caller
/// delivers the postings after its commit.
boxpp::ServiceResult<PspAnswer> approveLocked(BillingTx& tx,
                                              const PlayerDirectory& players,
                                              const BillingSettings& settings,
                                              const PspIntegrations& integrations,
                                              const PaymentTransactionData& latest,
                                              const std::string& response,
                                              const std::optional<bool>& failFundsConversion,
                                              const std::optional<bool>& failWithdrawalPreparation) noexcept;

} // namespace billing::withdrawals
