#include "billing/providers/fourbill/FourBillDepositWebhook.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/providers/fourbill/FourBillAmounts.hpp"
#include "billing/providers/fourbill/FourBillRouting.hpp"
#include "billing/providers/fourbill/FourBillRows.hpp"
#include "billing/providers/fourbill/FourBillStatusMapping.hpp"
#include "billing/providers/fourbill/FourBillWebhookSupport.hpp"
#include "billing/providers/fourbill/FourBillWireNames.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/models/providers/FourBillFindResponseValidator.hpp"

#include <string>

namespace billing::providers::fourbill
{

namespace
{

// The checks today's method makes on the payment's latest row (Pix.cpp:407-426), here made twice: before
// asking 4bill, and again on the locked row.
std::optional<BillingFailure> refusedLatestRow(const std::optional<PaymentTransactionData>& latest,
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
std::optional<BillingFailure> missingPayerData(const FourBillFoundTransaction& found, bool mercadoPago) noexcept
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
Outcome<std::optional<BillingFailure>> conversionFailed(BillingTx& tx,
                                                        const Billing& billing,
                                                        const PaymentTransactionData& latest,
                                                        billing_api::MoneyType moneyType,
                                                        billing_api::Currency currency,
                                                        std::int64_t cents,
                                                        const std::string& providerTransactionId,
                                                        const std::string& errorText) noexcept
{
  const Outcome<NewPaymentTransactionData> row = nextRow(latest,
                                                         billing_api::TransactionType::DepositCurrencyConversionFailed,
                                                         moneyType,
                                                         currency,
                                                         cents,
                                                         0,
                                                         std::nullopt,
                                                         providerTransactionId,
                                                         std::nullopt,
                                                         errorText);
  if (!row.ok())
  {
    return Outcome<std::optional<BillingFailure>>::fail(*row.failure);
  }
  const Outcome<PaymentTransactionData> stored = payments::record(tx, billing.settings(), *row.value);
  if (!stored.ok())
  {
    return Outcome<std::optional<BillingFailure>>::fail(*stored.failure);
  }
  return Outcome<std::optional<BillingFailure>>::of(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText));
}

payments::LedgerEffect effectOf(billing_api::TransactionType type) noexcept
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
Outcome<std::optional<BillingFailure>> recordStatus(BillingTx& tx,
                                                    Billing& billing,
                                                    const PaymentTransactionData& latest,
                                                    const std::optional<PaymentTransactionData>& link,
                                                    billing_api::TransactionType type,
                                                    const FourBillFoundTransaction& found,
                                                    const std::string& findText) noexcept
{
  const std::string providerTransactionId         = std::to_string(found.id().value_or(0));
  const std::int64_t paidCents                    = found.amount().value_or(0);
  const std::optional<billing_api::Currency> paid = currencyOf(found.amount_currency());
  if (!paid)
  {
    // TODO(billing): today an unknown currency is Currency::Invalid, whose conversion fails: a
    // DepositCurrencyConversionFailed row in that invalid currency, then a 500 (Pix.cpp:545-557). A row can't
    // hold an invalid currency, so here only the 500.
    return Outcome<std::optional<BillingFailure>>::of(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed,
                                                               "to base currency funds: unknown currency '" + found.amount_currency().value_or("") + "'"));
  }
  const Outcome<std::int64_t> paidBase = billing.exchange().toBase(paidCents, *paid);
  if (!paidBase.ok())
  {
    return conversionFailed(tx,
                            billing,
                            latest,
                            billing_api::MoneyType::RealMoney,
                            *paid,
                            paidCents,
                            providerTransactionId,
                            "to base currency funds: " + paidBase.failure->description());
  }
  // TODO(billing): the link's fee (in the provider's currency) is labelled with the latest row's money config:
  // after a Pending nudge the latest row is in the base currency, so a BRL fee is taken as USD (bug 7); kept.
  // Without a link row the fee is 0 (today's NULL sub-select). Today: Pix.cpp:559-568, MP.cpp:590-599.
  const std::int64_t linkFee          = link ? link->fee().value() : 0;
  const Outcome<std::int64_t> feeBase = billing.exchange().toBase(linkFee, latest.currency_id());
  if (!feeBase.ok())
  {
    return conversionFailed(tx,
                            billing,
                            latest,
                            latest.money_type_id(),
                            latest.currency_id(),
                            linkFee,
                            providerTransactionId,
                            "to base currency funds: " + feeBase.failure->description());
  }
  const std::optional<std::int64_t> credit = depositCredit(*paidBase.value, *feeBase.value);
  if (!credit)
  {
    return Outcome<std::optional<BillingFailure>>::fail(internal("4bill's paid amount less the fee overflows"));
  }
  const Outcome<NewPaymentTransactionData> row = nextRow(latest,
                                                         type,
                                                         billing_api::MoneyType::RealMoney,
                                                         billing.settings().base_currency(),
                                                         *credit,
                                                         *feeBase.value,
                                                         std::nullopt,
                                                         providerTransactionId,
                                                         nudgeText(latest.uuid()),
                                                         findText);
  if (!row.ok())
  {
    return Outcome<std::optional<BillingFailure>>::fail(*row.failure);
  }
  const Outcome<PaymentTransactionData> stored = payments::record(tx, billing.settings(), *row.value, effectOf(type));
  if (!stored.ok())
  {
    return Outcome<std::optional<BillingFailure>>::fail(*stored.failure);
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
    if (const std::optional<BillingFailure> notified = notifyPlayer(tx, billing, *stored.value, reason, baseDelta(billing, *credit), approved))
    {
      return Outcome<std::optional<BillingFailure>>::fail(*notified);
    }
  }
  return Outcome<std::optional<BillingFailure>>::of(std::optional<BillingFailure>());
}

} // namespace

std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::Uuid& transactionUuid) noexcept
{
  // The handler's lookup and FourBillFactory (DepositAPI.cpp:1402-1416).
  const Outcome<std::optional<PaymentTransactionData>> latest = latestRowOf(billing, transactionUuid);
  if (!latest.ok())
  {
    return latest.failure;
  }
  if (!*latest.value)
  {
    return badRequest("no transaction with uuid found: " + transactionUuid.value());
  }
  const Outcome<std::shared_ptr<FourBillGateway>> gateway = gatewayForPayment(billing, (*latest.value)->psp_id());
  if (!gateway.ok())
  {
    return gateway.failure;
  }
  const bool mercadoPago = (*gateway.value)->method() == billing_api::PspId::FourBillMercadoPago;

  const Outcome<std::optional<PaymentTransactionData>> link = billing.storage().read<std::optional<PaymentTransactionData>>(
    [&](BillingTx& tx)
    {
      return storage::latestRowOfType(tx, transactionUuid, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);
    });
  if (!link.ok())
  {
    return link.failure;
  }
  if (const std::optional<BillingFailure> refused = refusedLatestRow(*latest.value, *link.value, transactionUuid))
  {
    return refused;
  }

  // "4bill notifies us that transaction changed its status to the final one. In this case we should ask
  // directly the status via API" (Pix.cpp:377). The nudge has no signature: the truth is 4bill's signed answer.
  const std::optional<FourBillFindResponse> answer = (*gateway.value)->findTransaction(transactionUuid);
  if (!answer || !answer->response())
  {
    return badRequest(billing_api::DepositErrorCode::DepositFailToParseStatusResponse, "No 'response' field is provided in find response");
  }
  const FourBillFoundTransaction& found               = *answer->response();
  const Outcome<billing_api::TransactionType> rowType = depositRowType(found.status().value_or(0));
  if (!rowType.ok())
  {
    return rowType.failure;
  }
  if (const std::optional<BillingFailure> missing = missingPayerData(found, mercadoPago))
  {
    return missing;
  }
  const std::string findText = answerToWire(jsonOf<FourBillFindResponse, FourBillFindResponseValidator>(*answer));

  const Outcome<std::optional<BillingFailure>> written = billing.storage().write<std::optional<BillingFailure>>(
    [&](BillingTx& tx) -> Outcome<std::optional<BillingFailure>>
    {
      const Outcome<std::optional<PaymentTransactionData>> locked = storage::latestRowLocked(tx, transactionUuid);
      if (!locked.ok())
      {
        return Outcome<std::optional<BillingFailure>>::fail(*locked.failure);
      }
      const Outcome<std::optional<PaymentTransactionData>> lockedLink =
        storage::latestRowOfType(tx, transactionUuid, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);
      if (!lockedLink.ok())
      {
        return Outcome<std::optional<BillingFailure>>::fail(*lockedLink.failure);
      }
      if (const std::optional<BillingFailure> refused = refusedLatestRow(*locked.value, *lockedLink.value, transactionUuid))
      {
        return Outcome<std::optional<BillingFailure>>::fail(*refused);
      }
      return recordStatus(tx, billing, **locked.value, *lockedLink.value, *rowType.value, found, findText);
    });
  if (!written.ok())
  {
    return written.failure;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), transactionUuid);
  return *written.value;
}

} // namespace billing::providers::fourbill
