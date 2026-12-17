#include "billing/withdrawals/CancelByPrm.hpp"

#include "BillingService.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/CancelWithdrawal.hpp"

namespace billing::withdrawals
{

std::optional<boxpp::ServiceError> cancelWithdrawalByPrm(const BillingService& billing, const WithdrawalDecision& request) noexcept
{
  // TODO(billing): today an empty or missing withdrawal_request_uuid answered 400
  // NoRequestedTransactionsToApproveWithdrawalByPrm "transaction not found"; here boxpp refuses the body
  // (400, no code). Today: WithdrawalAPI.cpp:2406-2410.
  const boxpp::Uuid& uuid                                      = request.withdrawal_request_uuid();
  const std::string comment                                    = request.comment() ? std::string(request.comment()->value()) : std::string();
  const boxpp::ServiceResult<PaymentTransactionData> cancelled = billing.storage().write<PaymentTransactionData>(
    [&billing, &uuid, &comment](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> original =
        tx.firstRowOfType(uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer);
      if (!original.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(original));
      }

      if (!*original.value)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      return cancelWithdrawal(tx,
                              billing.settings(),
                              (*original.value)->id(),
                              billing_api::TransactionType::WithdrawalCancelledByPrm,
                              billing_api::UpdateBalanceReason::WithdrawalCancelByPrm,
                              comment);
    });

  if (!cancelled.ok())
  {
    return cancelled.error;
  }

  return std::nullopt;
}

} // namespace billing::withdrawals
