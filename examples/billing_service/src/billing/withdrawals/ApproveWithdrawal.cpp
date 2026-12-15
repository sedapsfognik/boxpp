#include "billing/withdrawals/ApproveWithdrawal.hpp"

#include "billing/core/Failures.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/withdrawals/FinalizeApproval.hpp"
#include "billing/withdrawals/RealIpRule.hpp"
#include "billing/withdrawals/StoredRequest.hpp"
#include "billing/withdrawals/Transitions.hpp"
#include "billing/withdrawals/WithdrawalRows.hpp"

namespace billing::withdrawals
{

Outcome<ProviderAnswer> approveLocked(BillingTx& tx,
                                      const Billing& billing,
                                      const PaymentTransactionData& latest,
                                      const std::string& response,
                                      const std::optional<bool>& failFundsConversion,
                                      const std::optional<bool>& failWithdrawalPreparation) noexcept
{
  if (const std::optional<BillingFailure> refused = checkTransition(billing_api::TransactionType::WithdrawalApprovedByPrm, latest))
  {
    return Outcome<ProviderAnswer>::fail(*refused);
  }
  const Outcome<std::optional<PaymentTransactionData>> original =
    storage::firstRowOfType(tx, latest.uuid(), billing_api::TransactionType::WithdrawalRequestedByPlayer);
  if (!original.ok())
  {
    return Outcome<ProviderAnswer>::fail(*original.failure);
  }
  if (!*original.value)
  {
    return Outcome<ProviderAnswer>::fail(
      badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "original withdrawal request not found"));
  }
  const Outcome<WithdrawalRequest> request = requestOfRow(**original.value);
  if (!request.ok())
  {
    return Outcome<ProviderAnswer>::fail(*request.failure);
  }
  // The approval row copies the latest row's fee (V2 and the Risk Manager; the legacy approval doesn't).
  const Outcome<NewPaymentTransactionData> row = decisionRow(latest, billing_api::TransactionType::WithdrawalApprovedByPrm, latest.fee().value(), 0, response);
  if (!row.ok())
  {
    return Outcome<ProviderAnswer>::fail(*row.failure);
  }
  // WithdrawalApproveByPrm (reason 7) moves no money: no posting.
  const Outcome<PaymentTransactionData> approval = payments::record(tx, billing.settings(), *row.value);
  if (!approval.ok())
  {
    return Outcome<ProviderAnswer>::fail(*approval.failure);
  }
  return finalizeWithdrawalApproval(tx, billing, *approval.value, **original.value, *request.value, failFundsConversion, failWithdrawalPreparation);
}

Outcome<ProviderAnswer> approveWithdrawal(const Billing& billing, const WithdrawalApprove& request) noexcept
{
  if (const std::optional<BillingFailure> noIp = checkRealIp(billing.settings(), request.customer_ip()))
  {
    return Outcome<ProviderAnswer>::fail(*noIp);
  }
  // TODO(billing): today a body without withdrawal_request_uuid answered 400 WithdrawalPreparationFailed
  // "has not identifier for transaction" and an empty one 400 NoRequestedTransactionsToApproveWithdrawalByPrm;
  // here boxpp refuses the body (400, no code). Today: WithdrawalAPI.cpp:1703-1712.
  const boxpp::Uuid& uuid            = request.withdrawal_request_uuid();
  const std::string response         = request.comment() ? std::string(request.comment()->value()) : std::string();
  const Outcome<ProviderAnswer> paid = billing.storage().write<ProviderAnswer>(
    [&billing, &request, &uuid, &response](BillingTx& tx) -> Outcome<ProviderAnswer>
    {
      // TODO(billing): review — changed from today: the process-wide m_TransactionMutex is replaced by the
      // payment's row lock, taken before the latest row is read (today read first, then locked).
      const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, uuid);
      if (!latest.ok())
      {
        return Outcome<ProviderAnswer>::fail(*latest.failure);
      }
      if (!*latest.value)
      {
        return Outcome<ProviderAnswer>::fail(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }
      return approveLocked(tx, billing, **latest.value, response, request.fail_funds_conversion(), request.fail_withdrawal_preparation());
    });
  if (!paid.ok())
  {
    return paid;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), uuid);
  return paid;
}

} // namespace billing::withdrawals
