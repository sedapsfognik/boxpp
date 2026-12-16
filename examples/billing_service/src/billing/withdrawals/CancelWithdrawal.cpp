#include "billing/withdrawals/CancelWithdrawal.hpp"

#include "billing/core/Failures.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/Transitions.hpp"
#include "billing/withdrawals/WithdrawalNotices.hpp"
#include "billing/withdrawals/WithdrawalRows.hpp"

namespace billing::withdrawals
{

boxpp::ServiceResult<PaymentTransactionData> cancelWithdrawal(BillingTx& tx,
                                                              const BillingSettings& settings,
                                                              const billing_api::PaymentTransactionRowId& requestRowId,
                                                              billing_api::TransactionType type,
                                                              billing_api::UpdateBalanceReason reason,
                                                              const std::string& comment) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> original = tx.rowById(requestRowId);
  if (!original.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::fail(boxpp::failureOf(original));
  }

  if (!*original.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::fail(
      badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }

  const PaymentTransactionData& request = **original.value;

  // Lock the payment before checking the transition, so an approval can't race the cancel into
  // returning money already paid out (today's FOR UPDATE).
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(request.uuid());
  if (!latest.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::fail(boxpp::failureOf(latest));
  }

  if (!*latest.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::fail(
      badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }

  if (const std::optional<boxpp::Failure> refused = checkTransition(type, *latest.value))
  {
    return boxpp::ServiceResult<PaymentTransactionData>::fail(*refused);
  }

  // TODO(billing): the cancel row keeps the original's fee but not its country tax (today's
  // TransactionParams passes the fee only), while the money returned includes both; kept. Today:
  // WithdrawalAPI.cpp:2364-2381.
  const boxpp::ServiceResult<NewPaymentTransactionData> row = decisionRow(request, type, request.fee().value(), 0, comment);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::fail(*row.failure);
  }

  const std::int64_t returned                                 = request.amount().value() + request.fee().value() + request.country_tax().value();
  const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx,
                                                                                 settings,
                                                                                 *row.value,
                                                                                 [returned, reason](const PaymentTransactionData& stored)
                                                                                 {
                                                                                   return ledger::withdrawalReturned(stored, returned, reason);
                                                                                 });
  if (!recorded.ok())
  {
    return recorded;
  }

  if (const std::optional<boxpp::Failure> noticed = notifyBalanceUpdated(tx,
                                                                         settings,
                                                                         BalanceUpdated::Fields{
                                                                           .player_id        = request.player_id(),
                                                                           .reason           = reason,
                                                                           .transaction_uuid = request.uuid(),
                                                                           .bonuses_updated  = false,
                                                                         }))
  {
    return boxpp::ServiceResult<PaymentTransactionData>::fail(*noticed);
  }

  return recorded;
}

} // namespace billing::withdrawals
