#include "billing/psps/fourbill/FourBillWithdrawalWebhook.hpp"

#include "BillingService.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/psps/fourbill/FourBillRouting.hpp"
#include "billing/psps/fourbill/FourBillRows.hpp"
#include "billing/psps/fourbill/FourBillStatusMapping.hpp"
#include "billing/psps/fourbill/FourBillWebhookSupport.hpp"
#include "billing/psps/fourbill/FourBillWireNames.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/psps/FourBillFindResponseValidator.hpp"

#include <limits>
#include <string>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::psps::fourbill
{

namespace
{

// The checks today's method makes on the payment's latest row (Pix.cpp:627-632), before asking 4bill and
// again on the locked row.
// TODO(billing): only an approved payout is final, so a repeated FAILED/CANCELLED nudge declined it again and
// refunded the player twice (withdrawalCancel doesn't check pending), and a SUCCESS after a decline took the
// pending amount again (bug 5). Concurrent nudges are now serialised by the payment's lock, and the ledger's
// idempotency key ({uuid}:{operation}) makes a repeated return a no-op on the balance (and refuses a payout
// of money no longer pending); the second decline row is still written, as today. Today: Pix.cpp:629-632,
// MP.cpp:660-663.
std::optional<boxpp::ServiceError> refusedLatestRow(const std::optional<PaymentTransactionData>& latest, const boxpp::Uuid& transactionUuid) noexcept
{
  if (!latest)
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + transactionUuid.value());
  }

  if (latest->type_id() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalAlreadyFinished, "transaction is already finished");
  }

  return std::nullopt;
}

// Today's getLatestWithdrawalApprovalAmounts (WithdrawalApprovalLookup.cpp:11-31): the latest row of type
// WithdrawalApprovedByPrm or WithdrawalApprovedByRiskManager, whose amount and fee the payout is.
boxpp::ServiceResult<std::optional<PaymentTransactionData>> approvalOf(BillingTx& tx, const boxpp::Uuid& transactionUuid) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> byPrm =
    tx.latestRowOfType(transactionUuid, billing_api::TransactionType::WithdrawalApprovedByPrm);
  if (!byPrm.ok())
  {
    return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::ofError(boxpp::errorOf(byPrm));
  }

  const boxpp::StorageResult<std::optional<PaymentTransactionData>> byRiskManager =
    tx.latestRowOfType(transactionUuid, billing_api::TransactionType::WithdrawalApprovedByRiskManager);
  if (!byRiskManager.ok())
  {
    return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::ofError(boxpp::errorOf(byRiskManager));
  }

  const std::optional<PaymentTransactionData>& prm         = *byPrm.value;
  const std::optional<PaymentTransactionData>& riskManager = *byRiskManager.value;
  if (!riskManager || !prm)
  {
    return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::of(riskManager ? riskManager : prm);
  }

  return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::of(riskManager->id().value() > prm->id().value() ? riskManager : prm);
}

boxpp::ServiceError noApproval() noexcept
{
  return internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "No initial withdrawal amount found");
}

// The payee's data a payout's find answer must carry when it has `fields` (Pix.cpp:696-713, MP.cpp:727-760).
std::optional<boxpp::ServiceError> missingPayeeData(const FourBillFoundTransaction& found, bool mercadoPago) noexcept
{
  if (!found.payer())
  {
    return std::nullopt;
  }

  const FourBillFoundFields& payee = *found.payer();
  if (mercadoPago)
  {
    // Today: "4bill not providing in find response for mercado cbucvu/phone/taxid" (MP.cpp:736).
    // TODO(billing): email, cbuCvu and phone are declared and never read, yet copied into the row's event and
    // the answer (bug 16); not ported, the row doesn't keep them.
    if (!payee.first_name())
    {
      return badRequest(billing_api::WithdrawalErrorCode::WithdrawalDataExtractionFailed, "No 'first_name' value acquired in find response");
    }

    if (!payee.last_name())
    {
      return badRequest(billing_api::WithdrawalErrorCode::WithdrawalDataExtractionFailed, "No 'last_name' value acquired in find response");
    }

    return std::nullopt;
  }

  if (!payee.pix_key())
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalDataExtractionFailed, "No 'pix_key' value acquired in find response");
  }

  if (!payee.tax_id())
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalDocumentIdExtractionFailed, "No 'tax_id' value acquired in find response");
  }

  return std::nullopt;
}

// The balance effect of each row (BalanceController.cpp:258-361).
payments::LedgerEffect effectOf(billing_api::TransactionType type, std::int64_t amountCents, std::int64_t feeCents) noexcept
{
  if (type == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
  {
    // WithdrawalApproveByPp: pending −(amount + fee); the fee is the house's. No tax on 4bill's rows.
    return [amountCents, feeCents](const PaymentTransactionData& stored)
    {
      return ledger::withdrawalPaid(stored, amountCents + feeCents, feeCents, 0);
    };
  }

  if (type == billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider)
  {
    // WithdrawalWebhookDeclineByPp → withdrawalCancel: the amount back to available. Its fee and tax come
    // from UpdateBalanceParams, which today's call leaves empty, so the approval's fee is not returned.
    return [amountCents](const PaymentTransactionData& stored)
    {
      return ledger::withdrawalReturned(stored, amountCents, billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp);
    };
  }

  // WithdrawalWebhookQueueByPp and (sic) ExpireDepositLink: the row alone.
  return payments::LedgerEffect{};
}

// Today's withdrawalCurrencyConversionFail in the webhook (Pix.cpp:719-754): the find's funds couldn't be
// converted, which today's code checks only to fail on (the row's amount is the approval's).
boxpp::ServiceResult<std::optional<boxpp::ServiceError>> conversionFailed(BillingTx& tx,
                                                                          const BillingService& billing,
                                                                          const PaymentTransactionData& latest,
                                                                          billing_api::Currency currency,
                                                                          std::int64_t cents,
                                                                          std::int64_t approvalFee,
                                                                          const std::string& pspTransactionId,
                                                                          const std::string& errorText) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row = nextRow(latest,
                                                                      billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed,
                                                                      billing_api::MoneyType::RealMoney,
                                                                      currency,
                                                                      cents,
                                                                      approvalFee,
                                                                      std::nullopt,
                                                                      pspTransactionId,
                                                                      std::nullopt,
                                                                      errorText);
  if (!row.ok())
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*row.error);
  }

  // TODO(billing): WithdrawalCurrencyToPpCurrencyConversionFail returns 4bill's amount in 4bill's currency
  // (BRL, ARS) to the player's available balance, not the pending base-currency amount; kept (the ledger
  // will refuse it: nothing is pending in that currency). Today: Pix.cpp:740-748.
  const boxpp::ServiceResult<PaymentTransactionData> stored =
    payments::record(tx,
                     billing.settings(),
                     *row.value,
                     [cents](const PaymentTransactionData& written)
                     {
                       return ledger::withdrawalReturned(written, cents, billing_api::UpdateBalanceReason::WithdrawalCurrencyToPpCurrencyConversionFail);
                     });

  if (!stored.ok())
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*stored.error);
  }

  return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::of(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText));
}

std::optional<billing_api::UpdateBalanceReason> notificationOf(billing_api::TransactionType type) noexcept
{
  switch (type)
  {
    case billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider:
      return billing_api::UpdateBalanceReason::WithdrawalApproveByPp;
    case billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider:
      return billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp;
    case billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider:
      return billing_api::UpdateBalanceReason::WithdrawalWebhookQueueByPp;
    default:
      return std::nullopt;
  }
}

// The new row on the locked payment, its posting and the player's notification (Pix.cpp:756-829 and the
// handler's WithdrawalAPI.cpp:1849-1902). The value is the failure to answer once this is committed.
boxpp::ServiceResult<std::optional<boxpp::ServiceError>> recordStatus(BillingTx& tx,
                                                                      BillingService& billing,
                                                                      const PaymentTransactionData& latest,
                                                                      const PaymentTransactionData& approval,
                                                                      billing_api::TransactionType type,
                                                                      const FourBillFoundTransaction& found,
                                                                      const std::string& findText) noexcept
{
  const std::string pspTransactionId              = std::to_string(found.id().value_or(0));
  const std::int64_t paidCents                    = found.amount().value_or(0);
  const std::int64_t approvedCents                = approval.amount().value();
  const std::int64_t approvedFee                  = approval.fee().value();
  const std::optional<billing_api::Currency> paid = currencyOf(found.amount_currency());
  if (!paid)
  {
    // TODO(billing): today an unknown currency is Currency::Invalid, whose conversion fails: a refund row in
    // that invalid currency, then a 500 (Pix.cpp:715-762). A row can't hold an invalid currency, so here only
    // the 500.
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::of(
      internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed,
               "to base currency funds: unknown currency '" + found.amount_currency().value_or("") + "'"));
  }

  const boxpp::ServiceResult<std::int64_t> paidBase = billing.exchange().toBase(paidCents, *paid);
  if (!paidBase.ok())
  {
    return conversionFailed(tx, billing, latest, *paid, paidCents, approvedFee, pspTransactionId, "to base currency funds: " + paidBase.error->message());
  }

  if (approvedFee > 0 && approvedCents > std::numeric_limits<std::int64_t>::max() - approvedFee)
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(internal("the approved amount with its fee overflows"));
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> row = nextRow(latest,
                                                                      type,
                                                                      billing_api::MoneyType::RealMoney,
                                                                      billing.settings().base_currency(),
                                                                      approvedCents,
                                                                      approvedFee,
                                                                      std::nullopt,
                                                                      pspTransactionId,
                                                                      nudgeText(latest.uuid()),
                                                                      findText);
  if (!row.ok())
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*row.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> stored = payments::record(tx, billing.settings(), *row.value, effectOf(type, approvedCents, approvedFee));
  if (!stored.ok())
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*stored.error);
  }

  // TODO(billing): today's handler reads the notification's documentId from the result's "transaction_type"
  // key (bug 3), and passes pix; notifyBalanceUpdated drops both (BalanceController.cpp:3487-3488) and
  // BalanceUpdated has no field for them, so neither is sent. Today: WithdrawalAPI.cpp:1846-1847.
  if (const std::optional<billing_api::UpdateBalanceReason> reason = notificationOf(type))
  {
    if (const std::optional<boxpp::ServiceError> notified = notifyPlayer(tx, billing, *stored.value, *reason, std::nullopt, false))
    {
      return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*notified);
    }
  }

  return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::of(std::optional<boxpp::ServiceError>());
}

} // namespace

std::optional<boxpp::ServiceError> recordPayoutStatus(BillingService& billing, const boxpp::Uuid& transactionUuid) noexcept
{
  // The handler's lookup and FourBillFactory (WithdrawalAPI.cpp:1817-1832).
  const boxpp::ServiceResult<std::optional<PaymentTransactionData>> latest = latestRowOf(billing, transactionUuid);
  if (!latest.ok())
  {
    return latest.error;
  }

  if (!*latest.value)
  {
    return badRequest("no transaction with uuid found: " + transactionUuid.value());
  }

  const boxpp::ServiceResult<std::shared_ptr<FourBillGateway>> gateway = gatewayForPayment(billing, (*latest.value)->psp_id());
  if (!gateway.ok())
  {
    return gateway.error;
  }

  const bool mercadoPago = (*gateway.value)->method() == billing_api::PspId::FourBillMercadoPago;
  if (const std::optional<boxpp::ServiceError> refused = refusedLatestRow(*latest.value, transactionUuid))
  {
    return refused;
  }

  const boxpp::ServiceResult<std::optional<PaymentTransactionData>> approval = billing.storage().read<std::optional<PaymentTransactionData>>(
    [&](BillingTx& tx)
    {
      return approvalOf(tx, transactionUuid);
    });

  if (!approval.ok())
  {
    return approval.error;
  }

  if (!*approval.value)
  {
    return noApproval();
  }

  // Poll after the nudge: the status is 4bill's answer to /transaction/find (Pix.cpp:607).
  const std::optional<FourBillFindResponse> answer = (*gateway.value)->findTransaction(transactionUuid);
  if (!answer || !answer->response())
  {
    return badRequest(billing_api::WithdrawalErrorCode::StatusExtractionFailed, "No 'response' field is provided in find response");
  }

  const FourBillFoundTransaction& found                            = *answer->response();
  const boxpp::ServiceResult<billing_api::TransactionType> rowType = withdrawalRowType(found.status().value_or(0));
  if (!rowType.ok())
  {
    return rowType.error;
  }

  if (const std::optional<boxpp::ServiceError> missing = missingPayeeData(found, mercadoPago))
  {
    return missing;
  }

  const std::string findText = answerToWire(jsonOf<FourBillFindResponse, FourBillFindResponseValidator>(*answer));

  const boxpp::ServiceResult<std::optional<boxpp::ServiceError>> written = billing.storage().write<std::optional<boxpp::ServiceError>>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<std::optional<boxpp::ServiceError>>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> locked = tx.latestRowLocked(transactionUuid);
      if (!locked.ok())
      {
        return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(boxpp::errorOf(locked));
      }

      if (const std::optional<boxpp::ServiceError> refused = refusedLatestRow(*locked.value, transactionUuid))
      {
        return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*refused);
      }

      const boxpp::ServiceResult<std::optional<PaymentTransactionData>> lockedApproval = approvalOf(tx, transactionUuid);
      if (!lockedApproval.ok())
      {
        return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*lockedApproval.error);
      }

      if (!*lockedApproval.value)
      {
        return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(noApproval());
      }

      return recordStatus(tx, billing, **locked.value, **lockedApproval.value, *rowType.value, found, findText);
    });

  if (!written.ok())
  {
    return written.error;
  }

  return *written.value;
}

} // namespace billing::psps::fourbill
