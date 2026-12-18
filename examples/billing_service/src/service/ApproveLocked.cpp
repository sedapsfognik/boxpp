#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/RealIpRule.hpp"
#include "logic/withdrawals/StoredRequest.hpp"
#include "logic/withdrawals/Transitions.hpp"
#include "logic/withdrawals/WithdrawalRows.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/service/ResultMacros.hpp>

boxpp::ServiceResult<PspAnswer> BillingService::approveLocked(billing::BillingTx& tx,
                                                              const billing_api::AccountServiceApiPrivateClient& accountService,
                                                              const BillingSettings& settings,
                                                              const billing::PspIntegrations& integrations,
                                                              const PaymentTransactionData& latest,
                                                              const std::string& response,
                                                              const std::optional<bool>& failFundsConversion,
                                                              const std::optional<bool>& failWithdrawalPreparation) noexcept
{
  TRY(billing::withdrawals::checkTransition(billing_api::TransactionType::WithdrawalApprovedByPrm, latest));

  const auto original = OR_400(tx.getFirstRowOfType(latest.uuid(), billing_api::TransactionType::WithdrawalRequestedByPlayer),
                               billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm,
                               "original withdrawal request not found");

  const auto request = TRY(billing::withdrawals::requestOfRow(original));

  // The approval row copies the latest row's fee (V2 and the Risk Manager; the legacy approval doesn't).
  const auto row = TRY(billing::withdrawals::getDecisionRow(latest, billing_api::TransactionType::WithdrawalApprovedByPrm, latest.fee().value(), 0, response));

  // WithdrawalApproveByPrm (reason 7) moves no money: no posting.
  const auto approval = TRY(billing::payments::record(tx, settings, row));

  return finalizeWithdrawalApproval(tx, accountService, settings, integrations, approval, original, request, failFundsConversion, failWithdrawalPreparation);
}
