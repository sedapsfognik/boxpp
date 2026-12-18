#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/models/TerminalDecisionValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/Transitions.hpp"
#include "logic/withdrawals/WithdrawalRows.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

boxpp::ServiceResult<PaymentTransactionData> BillingService::recordDecline(billing::BillingTx& tx,
                                                                           const BillingSettings& settings,
                                                                           const PaymentTransactionData& latest,
                                                                           billing_api::UpdateBalanceReason reason,
                                                                           const std::string& response) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row =
    billing::withdrawals::getDecisionRow(latest, billing_api::TransactionType::WithdrawalDeclinedByPrm, 0, 0, response);

  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  // TODO(billing): review — changed from today: a decline took the amount out of pending for good
  // (withdrawalDeclineByPrm: a confiscation, fee and tax left in pending); the ledger withholds the amount
  // instead, the player's but unplayable (ledger COMPATIBILITY.md, reasons 8 and 91). The fee and tax
  // stay pending, as today. Today: BalanceController.cpp:1206-1256.
  const std::int64_t withheld = latest.amount().value();
  return billing::payments::record(tx,
                                   settings,
                                   *row.value,
                                   [withheld, reason](const PaymentTransactionData& stored)
                                   {
                                     return billing::ledger::getWithdrawalWithheld(stored, withheld, reason);
                                   });
}
