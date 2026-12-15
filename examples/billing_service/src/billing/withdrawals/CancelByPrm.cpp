#include "billing/withdrawals/CancelByPrm.hpp"

#include "billing/core/Failures.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/withdrawals/CancelWithdrawal.hpp"

namespace billing::withdrawals
{

std::optional<BillingFailure> cancelWithdrawalByPrm(const Billing& billing, const WithdrawalDecision& request) noexcept
{
  // TODO(billing): today an empty or missing withdrawal_request_uuid answered 400
  // NoRequestedTransactionsToApproveWithdrawalByPrm "transaction not found"; here boxpp refuses the body
  // (400, no code). Today: WithdrawalAPI.cpp:2406-2410.
  const boxpp::Uuid& uuid                         = request.withdrawal_request_uuid();
  const std::string comment                       = request.comment() ? std::string(request.comment()->value()) : std::string();
  const Outcome<PaymentTransactionData> cancelled = billing.storage().write<PaymentTransactionData>(
    [&billing, &uuid, &comment](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      const Outcome<std::optional<PaymentTransactionData>> original =
        storage::firstRowOfType(tx, uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer);
      if (!original.ok())
      {
        return Outcome<PaymentTransactionData>::fail(*original.failure);
      }
      if (!*original.value)
      {
        return Outcome<PaymentTransactionData>::fail(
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
    return cancelled.failure;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), uuid);
  return std::nullopt;
}

} // namespace billing::withdrawals
