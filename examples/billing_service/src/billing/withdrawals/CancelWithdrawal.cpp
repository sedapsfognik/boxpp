#include "billing/withdrawals/CancelWithdrawal.hpp"

#include "billing/core/Failures.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/withdrawals/Transitions.hpp"
#include "billing/withdrawals/WithdrawalNotices.hpp"
#include "billing/withdrawals/WithdrawalRows.hpp"

namespace billing::withdrawals
{

Outcome<PaymentTransactionData> cancelWithdrawal(BillingTx& tx,
                                                 const BillingSettings& settings,
                                                 const billing_api::PaymentTransactionRowId& requestRowId,
                                                 billing_api::TransactionType type,
                                                 billing_api::UpdateBalanceReason reason,
                                                 const std::string& comment) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> original = storage::rowById(tx, requestRowId);
  if (!original.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*original.failure);
  }
  if (!*original.value)
  {
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }
  const PaymentTransactionData& request = **original.value;

  // Lock the payment before checking the transition, so an approval can't race the cancel into
  // returning money already paid out (today's FOR UPDATE).
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, request.uuid());
  if (!latest.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*latest.failure);
  }
  if (!*latest.value)
  {
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }
  if (const std::optional<BillingFailure> refused = checkTransition(type, *latest.value))
  {
    return Outcome<PaymentTransactionData>::fail(*refused);
  }

  // TODO(billing): the cancel row keeps the original's fee but not its country tax (today's
  // TransactionParams passes the fee only), while the money returned includes both; kept. Today:
  // WithdrawalAPI.cpp:2364-2381.
  const Outcome<NewPaymentTransactionData> row = decisionRow(request, type, request.fee().value(), 0, comment);
  if (!row.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*row.failure);
  }
  const std::int64_t returned                    = request.amount().value() + request.fee().value() + request.country_tax().value();
  const Outcome<PaymentTransactionData> recorded = payments::record(tx,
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
  if (const std::optional<BillingFailure> noticed = notifyBalanceUpdated(tx,
                                                                         settings,
                                                                         BalanceUpdated::Fields{
                                                                           .player_id        = request.player_id(),
                                                                           .reason           = reason,
                                                                           .transaction_uuid = request.uuid(),
                                                                           .bonuses_updated  = false,
                                                                         }))
  {
    return Outcome<PaymentTransactionData>::fail(*noticed);
  }
  return recorded;
}

} // namespace billing::withdrawals
