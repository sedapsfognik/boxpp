#pragma once

#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/models/PspAnswer.hpp"
#include "generated/cpp/models/requests/WithdrawalRequest.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "psps/PspIntegration.hpp"
#include "storage/BillingTx.hpp"

#include <optional>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

/// Today's finalizeWithdrawalApproval (WithdrawalAPI.cpp:1236-1686): pays an approved withdrawal out,
/// inside the approval's transaction (the WithdrawalApprovedByPrm row `approval` is written, the payment
/// locked). Builds the WithdrawalContext from the original request row, the request it keeps (`request`)
/// and the player's profile (Payplace needs the player's KYC name and document), dispatches on the
/// original row's provider (requestWithdrawal; approveWithdrawalByPrm for Internal and InternalCrypto)
/// and writes the BalanceUpdated notice with today's reason for that provider. A failure rolls the whole
/// approval back, the provider's rows included, as today; the caller delivers the postings after its
/// commit. The Test provider's flags come from the approval's body.
boxpp::ServiceResult<PspAnswer> finalizeWithdrawalApproval(BillingTx& tx,
                                                           const PlayerDirectory& players,
                                                           const BillingSettings& settings,
                                                           const PspIntegrations& integrations,
                                                           const PaymentTransactionData& approval,
                                                           const PaymentTransactionData& original,
                                                           const WithdrawalRequest& request,
                                                           const std::optional<bool>& failFundsConversion,
                                                           const std::optional<bool>& failWithdrawalPreparation) noexcept;

} // namespace billing::withdrawals
