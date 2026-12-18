#include "psps/fourbill/FourBillDepositWebhook.hpp"

#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/models/psps/FourBillFindResponseValidator.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "psps/fourbill/FourBillAmounts.hpp"
#include "psps/fourbill/FourBillRouting.hpp"
#include "psps/fourbill/FourBillRows.hpp"
#include "psps/fourbill/FourBillStatusMapping.hpp"
#include "psps/fourbill/FourBillWebhookSupport.hpp"
#include "psps/fourbill/FourBillWireNames.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::psps::fourbill
{

namespace
{

// The checks today's method makes on the payment's latest row (Pix.cpp:407-426), here made twice: before
// asking 4bill, and again on the locked row.
std::optional<boxpp::ServiceError> getRefusedLatestRow(const std::optional<PaymentTransactionData>& latest,
                                                       const std::optional<PaymentTransactionData>& link,
                                                       const boxpp::Uuid& transactionUuid) noexcept
{
  if (!latest)
  {
    return badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + transactionUuid.value());
  }

  // TODO(billing): only an approved deposit is final: a declined, failed or expired one is moved again by the
  // next nudge (kept, as today; Pix.cpp:413-416). Concurrent nudges are serialised by the lock (bug 6).
  if (latest->type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return badRequest(billing_api::DepositErrorCode::DepositAlreadyFinished, "transaction is already finished");
  }

  if (latest->type_id() == billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider && !link)
  {
    return internal(billing_api::DepositErrorCode::DepositInsufficientData, "No initial amount found");
  }

  return std::nullopt;
}

// The payer's data a deposit's find answer must carry (Pix.cpp:487-501, MP.cpp:499-527).
std::optional<boxpp::ServiceError> getMissingPayerData(const FourBillFoundTransaction& found, bool mercadoPago) noexcept
{
  if (!found.payer())
  {
    return badRequest(billing_api::DepositErrorCode::DepositInsufficientData, "Missing payment details in find response");
  }

  const FourBillFoundFields& payer = *found.payer();
  if (mercadoPago)
  {
    // TODO(billing): a deposit's missing data answers WithdrawalErrorCode::WithdrawalDataExtractionFailed
    // (bug 15); kept. Today: MP.cpp:514-526.
    if (!payer.first_name())
    {
      return badRequest(billing_api::WithdrawalErrorCode::WithdrawalDataExtractionFailed, "No 'first_name' value acquired in find response");
    }

    if (!payer.last_name())
    {
      return badRequest(billing_api::WithdrawalErrorCode::WithdrawalDataExtractionFailed, "No 'last_name' value acquired in find response");
    }

    if (!payer.tax_id())
    {
      return badRequest(billing_api::WithdrawalErrorCode::WithdrawalDataExtractionFailed, "No 'tax_id' value acquired in find response");
    }

    return std::nullopt;
  }

  if (!payer.tax_id())
  {
    return badRequest(billing_api::DepositErrorCode::DepositDocumentIdExtractionFailed, "No 'tax_id' value acquired in find response");
  }

  return std::nullopt;
}

// Today's depositCurrencyConversionFail in the webhook (Pix.cpp:508-541): DepositCurrencyConversionFailed with
// the funds that didn't convert, no request, the error as the response; no balance effect. Then a 500.
boxpp::ServiceResult<std::optional<boxpp::ServiceError>> conversionFailed(BillingTx& tx,
                                                                          const BillingService& billing,
                                                                          const PaymentTransactionData& latest,
                                                                          billing_api::MoneyType moneyType,
                                                                          billing_api::Currency currency,
                                                                          std::int64_t cents,
                                                                          const std::string& pspTransactionId,
                                                                          const std::string& errorText) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> nextRow = getNextRow(latest,
                                                                             billing_api::TransactionType::DepositCurrencyConversionFailed,
                                                                             moneyType,
                                                                             currency,
                                                                             cents,
                                                                             0,
                                                                             std::nullopt,
                                                                             pspTransactionId,
                                                                             std::nullopt,
                                                                             errorText);

  if (!nextRow.ok())
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*nextRow.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> stored = payments::record(tx, billing.getSettings(), *nextRow.value);
  if (!stored.ok())
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*stored.error);
  }

  return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::of(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText));
}

payments::LedgerEffect getEffect(billing_api::TransactionType type) noexcept
{
  if (type != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    // DepositRequestByPlayerFail, DepositDeclineByPp, DepositQueueByPp, ExpireDepositLink: the row alone.
    return payments::LedgerEffect{};
  }

  return [](const PaymentTransactionData& stored)
  {
    return ledger::depositApproved(stored, stored.amount().value());
  };
}

// The new row on the locked payment, its posting and the player's notification (Pix.cpp:543-596 and the
// handler's DepositAPI.cpp:1431-1466). The value is the failure to answer once this is committed.
boxpp::ServiceResult<std::optional<boxpp::ServiceError>> recordStatus(BillingTx& tx,
                                                                      BillingService& billing,
                                                                      const PaymentTransactionData& latest,
                                                                      const std::optional<PaymentTransactionData>& link,
                                                                      billing_api::TransactionType type,
                                                                      const FourBillFoundTransaction& found,
                                                                      const std::string& findText) noexcept
{
  const std::string pspTransactionId                  = std::to_string(found.id().value_or(0));
  const std::int64_t paidCents                        = found.amount().value_or(0);
  const std::optional<billing_api::Currency> currency = getCurrency(found.amount_currency());
  if (!currency)
  {
    // TODO(billing): today an unknown currency is Currency::Invalid, whose conversion fails: a
    // DepositCurrencyConversionFailed row in that invalid currency, then a 500 (Pix.cpp:545-557). A row can't
    // hold an invalid currency, so here only the 500.
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::of(
      internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed,
               "to base currency funds: unknown currency '" + found.amount_currency().value_or("") + "'"));
  }

  const boxpp::ServiceResult<std::int64_t> paidBase = billing.getExchange().toBase(paidCents, *currency);
  if (!paidBase.ok())
  {
    return conversionFailed(
      tx, billing, latest, billing_api::MoneyType::RealMoney, *currency, paidCents, pspTransactionId, "to base currency funds: " + paidBase.error->message());
  }

  // TODO(billing): the link's fee (in the provider's currency) is labelled with the latest row's money config:
  // after a Pending nudge the latest row is in the base currency, so a BRL fee is taken as USD (bug 7); kept.
  // Without a link row the fee is 0 (today's NULL sub-select). Today: Pix.cpp:559-568, MP.cpp:590-599.
  const std::int64_t linkFee                       = link ? link->fee().value() : 0;
  const boxpp::ServiceResult<std::int64_t> feeBase = billing.getExchange().toBase(linkFee, latest.currency_id());
  if (!feeBase.ok())
  {
    return conversionFailed(
      tx, billing, latest, latest.money_type_id(), latest.currency_id(), linkFee, pspTransactionId, "to base currency funds: " + feeBase.error->message());
  }

  const std::optional<std::int64_t> depositCredit = getDepositCredit(*paidBase.value, *feeBase.value);
  if (!depositCredit)
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(internal("4bill's paid amount less the fee overflows"));
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> nextRow = getNextRow(latest,
                                                                             type,
                                                                             billing_api::MoneyType::RealMoney,
                                                                             billing.getSettings().base_currency(),
                                                                             *depositCredit,
                                                                             *feeBase.value,
                                                                             std::nullopt,
                                                                             pspTransactionId,
                                                                             nudgeText(latest.uuid()),
                                                                             findText);

  if (!nextRow.ok())
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*nextRow.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> stored = payments::record(tx, billing.getSettings(), *nextRow.value, getEffect(type));
  if (!stored.ok())
  {
    return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*stored.error);
  }

  // Today's handler notifies an approval (with the bonuses) and a decline, with the delta.
  // TODO(billing): the notification also carried document_id, which notifyBalanceUpdated drops
  // (BalanceController.cpp:3478-3534); BalanceUpdated has no field for it.
  const bool approved = type == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;

  const bool declined =
    type == billing_api::TransactionType::DepositRequestedByPlayerFailed || type == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;

  if (approved || declined)
  {
    const billing_api::UpdateBalanceReason reason =
      approved ? billing_api::UpdateBalanceReason::DepositApproveByPp : billing_api::UpdateBalanceReason::DepositDeclineByPp;

    if (const std::optional<boxpp::ServiceError> notified = notifyPlayer(tx, billing, *stored.value, reason, getBaseDelta(billing, *depositCredit), approved))
    {
      return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*notified);
    }
  }

  return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::of(std::optional<boxpp::ServiceError>());
}

} // namespace

std::optional<boxpp::ServiceError> recordDepositStatus(BillingService& billing, const boxpp::Uuid& transactionUuid) noexcept
{
  // The handler's lookup and FourBillFactory (DepositAPI.cpp:1402-1416).
  const boxpp::ServiceResult<std::optional<PaymentTransactionData>> latestRowOf = getLatestRowOf(billing, transactionUuid);
  if (!latestRowOf.ok())
  {
    return latestRowOf.error;
  }

  if (!*latestRowOf.value)
  {
    return badRequest("no transaction with uuid found: " + transactionUuid.value());
  }

  const boxpp::ServiceResult<std::shared_ptr<FourBillGateway>> gatewayForPayment = getGatewayForPayment(billing, (*latestRowOf.value)->psp_id());
  if (!gatewayForPayment.ok())
  {
    return gatewayForPayment.error;
  }

  const bool mercadoPago = (*gatewayForPayment.value)->getMethod() == billing_api::PspId::FourBillMercadoPago;

  const boxpp::StorageResult<std::optional<PaymentTransactionData>> link =
    billing.getStorage().getLatestRowOfType(transactionUuid, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);

  if (!link.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(link));
  }

  if (const std::optional<boxpp::ServiceError> refusedLatestRow = getRefusedLatestRow(*latestRowOf.value, *link.value, transactionUuid))
  {
    return refusedLatestRow;
  }

  // "4bill notifies us that transaction changed its status to the final one. In this case we should ask
  // directly the status via API" (Pix.cpp:377). The nudge has no signature: the truth is 4bill's signed answer.
  const std::optional<FourBillFindResponse> transaction = (*gatewayForPayment.value)->getTransaction(transactionUuid);
  if (!transaction || !transaction->response())
  {
    return badRequest(billing_api::DepositErrorCode::DepositFailToParseStatusResponse, "No 'response' field is provided in find response");
  }

  const FourBillFoundTransaction& found                                   = *transaction->response();
  const boxpp::ServiceResult<billing_api::TransactionType> depositRowType = getDepositRowType(found.status().value_or(0));
  if (!depositRowType.ok())
  {
    return depositRowType.error;
  }

  if (const std::optional<boxpp::ServiceError> missingPayerData = getMissingPayerData(found, mercadoPago))
  {
    return missingPayerData;
  }

  const std::string findText = answerToWire(getJson<FourBillFindResponse, FourBillFindResponseValidator>(*transaction));

  const boxpp::ServiceResult<std::optional<boxpp::ServiceError>> written = billing.getStorage().write<std::optional<boxpp::ServiceError>>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<std::optional<boxpp::ServiceError>>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(transactionUuid);
      if (!latestRowLocked.ok())
      {
        return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(boxpp::errorOf(latestRowLocked));
      }

      const boxpp::StorageResult<std::optional<PaymentTransactionData>> lockedLink =
        tx.getLatestRowOfType(transactionUuid, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);

      if (!lockedLink.ok())
      {
        return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(boxpp::errorOf(lockedLink));
      }

      if (const std::optional<boxpp::ServiceError> refusedLatestRow = getRefusedLatestRow(*latestRowLocked.value, *lockedLink.value, transactionUuid))
      {
        return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(*refusedLatestRow);
      }

      return recordStatus(tx, billing, **latestRowLocked.value, *lockedLink.value, *depositRowType.value, found, findText);
    });

  if (!written.ok())
  {
    return written.error;
  }

  return *written.value;
}

} // namespace billing::psps::fourbill
