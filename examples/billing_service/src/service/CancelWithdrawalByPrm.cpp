#include "billing/withdrawals/CancelWithdrawal.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/service/ServiceErrors.hpp>

// PRM cancels a withdrawal (today's cancelWithdrawalByPrm, WithdrawalAPI.cpp:2400-2440): the money goes back to the
// player. A refusal answers 400, a database that failed 503.

boxpp::ServiceResult<void> BillingService::cancelWithdrawalByPrm(const WithdrawalDecision& request) noexcept
{
  // TODO(billing): today an empty or missing withdrawal_request_uuid answered 400
  // NoRequestedTransactionsToApproveWithdrawalByPrm "transaction not found"; here boxpp refuses the body
  // (400, no code). Today: WithdrawalAPI.cpp:2406-2410.
  const boxpp::Uuid& uuid                                      = request.withdrawal_request_uuid();
  const std::string comment                                    = request.comment() ? std::string(request.comment()->value()) : std::string();
  const boxpp::ServiceResult<PaymentTransactionData> cancelled = storage().write<PaymentTransactionData>(
    [this, &uuid, &comment](billing::BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> original =
        tx.firstRowOfType(uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer);
      if (!original.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::asServiceError(boxpp::errorOf(original)));
      }

      if (!*original.value)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      return billing::withdrawals::cancelWithdrawal(tx,
                                                    settings(),
                                                    (*original.value)->id(),
                                                    billing_api::TransactionType::WithdrawalCancelledByPrm,
                                                    billing_api::UpdateBalanceReason::WithdrawalCancelByPrm,
                                                    comment);
    });

  return cancelled.ok() ? boxpp::ServiceResult<void>::of() : boxpp::ServiceResult<void>::ofError(as400Or503(*cancelled.error));
}
