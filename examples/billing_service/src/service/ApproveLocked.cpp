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
                                                              const billing::PlayerDirectory& players,
                                                              const BillingSettings& settings,
                                                              const billing::PspIntegrations& integrations,
                                                              const PaymentTransactionData& latest,
                                                              const std::string& response,
                                                              const std::optional<bool>& failFundsConversion,
                                                              const std::optional<bool>& failWithdrawalPreparation) noexcept
{
  if (const std::optional<boxpp::ServiceError> refused = billing::withdrawals::checkTransition(billing_api::TransactionType::WithdrawalApprovedByPrm, latest))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*refused);
  }

  const auto original = OR_400(tx.getFirstRowOfType(latest.uuid(), billing_api::TransactionType::WithdrawalRequestedByPlayer),
                               billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm,
                               "original withdrawal request not found");

  const boxpp::ServiceResult<WithdrawalRequest> request = billing::withdrawals::requestOfRow(original);
  if (!request.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*request.error);
  }

  // The approval row copies the latest row's fee (V2 and the Risk Manager; the legacy approval doesn't).
  const boxpp::ServiceResult<NewPaymentTransactionData> row =
    billing::withdrawals::getDecisionRow(latest, billing_api::TransactionType::WithdrawalApprovedByPrm, latest.fee().value(), 0, response);

  if (!row.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*row.error);
  }

  // WithdrawalApproveByPrm (reason 7) moves no money: no posting.
  const boxpp::ServiceResult<PaymentTransactionData> approval = billing::payments::record(tx, settings, *row.value);
  if (!approval.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*approval.error);
  }

  return finalizeWithdrawalApproval(
    tx, players, settings, integrations, *approval.value, original, *request.value, failFundsConversion, failWithdrawalPreparation);
}
