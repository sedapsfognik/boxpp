#include "billing/withdrawals/DeclineWithdrawal.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/Transitions.hpp"
#include "billing/withdrawals/WithdrawalRows.hpp"
#include "generated/cpp/models/TerminalDecisionValidator.hpp"

namespace billing::withdrawals
{

boxpp::ServiceResult<PaymentTransactionData> recordDecline(BillingTx& tx,
                                                           const BillingSettings& settings,
                                                           const PaymentTransactionData& latest,
                                                           billing_api::UpdateBalanceReason reason,
                                                           const std::string& response) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row = decisionRow(latest, billing_api::TransactionType::WithdrawalDeclinedByPrm, 0, 0, response);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  // TODO(billing): review — changed from today: a decline took the amount out of pending for good
  // (withdrawalDeclineByPrm: a confiscation, fee and tax left in pending); the ledger withholds the amount
  // instead, the player's but unplayable (ledger COMPATIBILITY.md, reasons 8 and 91). The fee and tax
  // stay pending, as today. Today: BalanceController.cpp:1206-1256.
  const std::int64_t withheld = latest.amount().value();
  return payments::record(tx,
                          settings,
                          *row.value,
                          [withheld, reason](const PaymentTransactionData& stored)
                          {
                            return ledger::withdrawalWithheld(stored, withheld, reason);
                          });
}

boxpp::ServiceResult<TerminalDecision> declineWithdrawal(const BillingService& billing, const WithdrawalDecision& request) noexcept
{
  const boxpp::Uuid& uuid                                     = request.withdrawal_request_uuid();
  const std::string comment                                   = request.comment() ? std::string(request.comment()->value()) : std::string();
  const boxpp::ServiceResult<PaymentTransactionData> declined = billing.storage().write<PaymentTransactionData>(
    [&billing, &uuid, &comment](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      // TODO(billing): review — changed from today: the decline checked the transition before its
      // transaction and without FOR UPDATE (bug B7), under a process-wide mutex; here the payment is locked
      // first. Today: WithdrawalAPI.cpp:2258-2270.
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
      if (!latest.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(latest));
      }

      if (!*latest.value)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      if (const std::optional<boxpp::ServiceError> refused = checkTransition(billing_api::TransactionType::WithdrawalDeclinedByPrm, *latest.value))
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(*refused);
      }

      return recordDecline(tx, billing.settings(), **latest.value, billing_api::UpdateBalanceReason::WithdrawalDeclineByPrm, comment);
    });

  if (!declined.ok())
  {
    return boxpp::ServiceResult<TerminalDecision>::ofError(*declined.error);
  }

  // TODO(account_service): today the decline e-mails the player (template WithdrawalDecline, data {uuid,
  // amount: the latest row's funds as text, comment}) from a detached thread after the answer; e-mails
  // are account_service's, which must send it on billing's PaymentTransactionRecorded event of the
  // WithdrawalDeclinedByPrm row. Today: WithdrawalAPI.cpp:3017-3043.
  return boxpp::ServiceResult<TerminalDecision>::of(expectValid(TerminalDecisionValidator::create(true), "TerminalDecision"));
}

} // namespace billing::withdrawals
