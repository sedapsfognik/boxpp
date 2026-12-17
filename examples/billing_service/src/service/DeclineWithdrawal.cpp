#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/withdrawals/RecordDecline.hpp"
#include "generated/cpp/models/TerminalDecisionValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/Transitions.hpp"
#include "logic/withdrawals/WithdrawalRows.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/service/ServiceErrors.hpp>

// PRM declines a withdrawal (today's declineWithdrawalByPrm, WithdrawalAPI.cpp:2240-2300): the payment locked, the
// transition checked, the WithdrawalDeclinedByPrm row and its withheld posting. A refusal answers 400, a database
// that failed 503.

boxpp::ServiceResult<TerminalDecision> BillingService::declineWithdrawal(const WithdrawalDecision& request) noexcept
{
  const boxpp::Uuid& uuid                                     = request.withdrawal_request_uuid();
  const std::string comment                                   = request.comment() ? std::string(request.comment()->value()) : std::string();
  const boxpp::ServiceResult<PaymentTransactionData> declined = storage().write<PaymentTransactionData>(
    [this, &uuid, &comment](billing::BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      // TODO(billing): review — changed from today: the decline checked the transition before its
      // transaction and without FOR UPDATE (bug B7), under a process-wide mutex; here the payment is locked
      // first. Today: WithdrawalAPI.cpp:2258-2270.
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
      if (!latest.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::asServiceError(boxpp::errorOf(latest)));
      }

      if (!*latest.value)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      if (const std::optional<boxpp::ServiceError> refused =
            billing::withdrawals::checkTransition(billing_api::TransactionType::WithdrawalDeclinedByPrm, *latest.value))
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(*refused);
      }

      return billing::withdrawals::recordDecline(tx, settings(), **latest.value, billing_api::UpdateBalanceReason::WithdrawalDeclineByPrm, comment);
    });

  if (!declined.ok())
  {
    return boxpp::ServiceResult<TerminalDecision>::ofError(as400Or503(*declined.error));
  }

  // TODO(account_service): today the decline e-mails the player (template WithdrawalDecline, data {uuid,
  // amount: the latest row's funds as text, comment}) from a detached thread after the answer; e-mails
  // are account_service's, which must send it on billing's PaymentTransactionRecorded event of the
  // WithdrawalDeclinedByPrm row. Today: WithdrawalAPI.cpp:3017-3043.
  return boxpp::ServiceResult<TerminalDecision>::of(billing::expectValid(TerminalDecisionValidator::create(true), "TerminalDecision"));
}
