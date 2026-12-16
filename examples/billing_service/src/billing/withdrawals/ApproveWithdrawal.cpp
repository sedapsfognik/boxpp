#include "billing/withdrawals/ApproveWithdrawal.hpp"

#include "BillingService.hpp"
#include "billing/core/Failures.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/FinalizeApproval.hpp"
#include "billing/withdrawals/RealIpRule.hpp"
#include "billing/withdrawals/StoredRequest.hpp"
#include "billing/withdrawals/Transitions.hpp"
#include "billing/withdrawals/WithdrawalRows.hpp"

namespace billing::withdrawals
{

boxpp::Outcome<PspAnswer> approveLocked(BillingTx& tx,
                                        const BillingService& billing,
                                        const PaymentTransactionData& latest,
                                        const std::string& response,
                                        const std::optional<bool>& failFundsConversion,
                                        const std::optional<bool>& failWithdrawalPreparation) noexcept
{
  if (const std::optional<boxpp::Failure> refused = checkTransition(billing_api::TransactionType::WithdrawalApprovedByPrm, latest))
  {
    return boxpp::Outcome<PspAnswer>::fail(*refused);
  }

  const boxpp::Outcome<std::optional<PaymentTransactionData>> original =
    boxpp::Outcome<std::optional<PaymentTransactionData>>::of(tx.firstRowOfType(latest.uuid(), billing_api::TransactionType::WithdrawalRequestedByPlayer));
  if (!original.ok())
  {
    return boxpp::Outcome<PspAnswer>::fail(*original.failure);
  }

  if (!*original.value)
  {
    return boxpp::Outcome<PspAnswer>::fail(
      badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "original withdrawal request not found"));
  }

  const boxpp::Outcome<WithdrawalRequest> request = requestOfRow(**original.value);
  if (!request.ok())
  {
    return boxpp::Outcome<PspAnswer>::fail(*request.failure);
  }

  // The approval row copies the latest row's fee (V2 and the Risk Manager; the legacy approval doesn't).
  const boxpp::Outcome<NewPaymentTransactionData> row =
    decisionRow(latest, billing_api::TransactionType::WithdrawalApprovedByPrm, latest.fee().value(), 0, response);
  if (!row.ok())
  {
    return boxpp::Outcome<PspAnswer>::fail(*row.failure);
  }

  // WithdrawalApproveByPrm (reason 7) moves no money: no posting.
  const boxpp::Outcome<PaymentTransactionData> approval = payments::record(tx, billing.settings(), *row.value);
  if (!approval.ok())
  {
    return boxpp::Outcome<PspAnswer>::fail(*approval.failure);
  }

  return finalizeWithdrawalApproval(tx, billing, *approval.value, **original.value, *request.value, failFundsConversion, failWithdrawalPreparation);
}

boxpp::Outcome<PspAnswer> approveWithdrawal(const BillingService& billing, const WithdrawalApprove& request) noexcept
{
  if (const std::optional<boxpp::Failure> noIp = checkRealIp(billing.settings(), request.customer_ip()))
  {
    return boxpp::Outcome<PspAnswer>::fail(*noIp);
  }

  // TODO(billing): today a body without withdrawal_request_uuid answered 400 WithdrawalPreparationFailed
  // "has not identifier for transaction" and an empty one 400 NoRequestedTransactionsToApproveWithdrawalByPrm;
  // here boxpp refuses the body (400, no code). Today: WithdrawalAPI.cpp:1703-1712.
  const boxpp::Uuid& uuid              = request.withdrawal_request_uuid();
  const std::string response           = request.comment() ? std::string(request.comment()->value()) : std::string();
  const boxpp::Outcome<PspAnswer> paid = billing.storage().write<PspAnswer>(
    [&billing, &request, &uuid, &response](BillingTx& tx) -> boxpp::Outcome<PspAnswer>
    {
      // TODO(billing): review — changed from today: the process-wide m_TransactionMutex is replaced by the
      // payment's row lock, taken before the latest row is read (today read first, then locked).
      const boxpp::Outcome<std::optional<PaymentTransactionData>> latest = boxpp::Outcome<std::optional<PaymentTransactionData>>::of(tx.latestRowLocked(uuid));
      if (!latest.ok())
      {
        return boxpp::Outcome<PspAnswer>::fail(*latest.failure);
      }

      if (!*latest.value)
      {
        return boxpp::Outcome<PspAnswer>::fail(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      return approveLocked(tx, billing, **latest.value, response, request.fail_funds_conversion(), request.fail_withdrawal_preparation());
    });
  if (!paid.ok())
  {
    return paid;
  }

  return paid;
}

} // namespace billing::withdrawals
