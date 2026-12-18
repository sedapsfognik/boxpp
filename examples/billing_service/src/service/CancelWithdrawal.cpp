#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/withdrawals/WithdrawalNotices.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/Transitions.hpp"
#include "logic/withdrawals/WithdrawalRows.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

boxpp::ServiceResult<PaymentTransactionData> BillingService::cancelWithdrawal(billing::BillingTx& tx,
                                                                              const BillingSettings& settings,
                                                                              const billing_api::PaymentTransactionRowId& requestRowId,
                                                                              billing_api::TransactionType type,
                                                                              billing_api::UpdateBalanceReason reason,
                                                                              const std::string& comment) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> rowById = tx.getRowById(requestRowId);
  if (!rowById.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(rowById));
  }

  if (!*rowById.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }

  const PaymentTransactionData& request = **rowById.value;

  // Lock the payment before checking the transition, so an approval can't race the cancel into
  // returning money already paid out (today's FOR UPDATE).
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(request.uuid());
  if (!latestRowLocked.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }

  if (const std::optional<boxpp::ServiceError> refused = billing::withdrawals::checkTransition(type, *latestRowLocked.value))
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*refused);
  }

  // TODO(billing): the cancel row keeps the original's fee but not its country tax (today's
  // TransactionParams passes the fee only), while the money returned includes both; kept. Today:
  // WithdrawalAPI.cpp:2364-2381.
  const boxpp::ServiceResult<NewPaymentTransactionData> row = billing::withdrawals::getDecisionRow(request, type, request.fee().value(), 0, comment);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  const std::int64_t returned = request.amount().value() + request.fee().value() + request.country_tax().value();

  const boxpp::ServiceResult<PaymentTransactionData> recorded =
    billing::payments::record(tx,
                              settings,
                              *row.value,
                              [returned, reason](const PaymentTransactionData& stored)
                              {
                                return billing::ledger::withdrawalReturned(stored, returned, reason);
                              });

  if (!recorded.ok())
  {
    return recorded;
  }

  if (const std::optional<boxpp::ServiceError> noticed = billing::withdrawals::notifyBalanceUpdated(tx,
                                                                                                    settings,
                                                                                                    BalanceUpdated::Fields{
                                                                                                      .player_id        = request.player_id(),
                                                                                                      .reason           = reason,
                                                                                                      .transaction_uuid = request.uuid(),
                                                                                                      .bonuses_updated  = false,
                                                                                                    }))
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*noticed);
  }

  return recorded;
}
