#include "psps/payplace/PayplaceWithdrawalWebhook.hpp"

#include "billing/ledger/LedgerRequests.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/PayplaceFiscalRequestTypeConversions.hpp"
#include "generated/cpp/enums/PayplacePaymentNetworkConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/account/BillingPlayerProfile.hpp"
#include "generated/cpp/models/psps/PayplaceFiscalPayoutValidator.hpp"
#include "generated/cpp/models/psps/PayplaceFiscalReceiptValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/payplace/PayplaceAmounts.hpp"
#include "psps/payplace/PayplaceCallbackFields.hpp"
#include "psps/payplace/PayplaceCodes.hpp"
#include "psps/payplace/PayplaceFiscal.hpp"
#include "psps/payplace/PayplaceRows.hpp"
#include "psps/payplace/PayplaceVariants.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <string>
#include <vector>

#include <boxpp/EnumConversions.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::payplace
{

namespace
{

/// Today's {"error": {"code", "description"}} text of a failed conversion (PayplacePp.cpp:1162-1166).
std::string getConversionErrorJson(const std::string& description) noexcept
{
  nlohmann::json error = nlohmann::json::object();
  error["code"]        = static_cast<std::int32_t>(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed); // safe: a new object
  error["description"] = description;                                                                              // safe: a new object
  nlohmann::json body  = nlohmann::json::object();
  body["error"]        = error; // safe: a new object
  return body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// The withdrawal's approval: its latest WithdrawalApprovedByPrm or WithdrawalApprovedByRiskManager row
/// (getLatestWithdrawalApprovalAmounts, WithdrawalApprovalLookup.cpp:11-31).
boxpp::ServiceResult<std::optional<PaymentTransactionData>> getApproval(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowOfType =
    tx.getLatestRowOfType(uuid, billing_api::TransactionType::WithdrawalApprovedByPrm);

  if (!latestRowOfType.ok())
  {
    return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::ofError(boxpp::errorOf(latestRowOfType));
  }

  const boxpp::StorageResult<std::optional<PaymentTransactionData>> byRiskManager =
    tx.getLatestRowOfType(uuid, billing_api::TransactionType::WithdrawalApprovedByRiskManager);

  if (!byRiskManager.ok())
  {
    return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::ofError(boxpp::errorOf(byRiskManager));
  }

  const std::optional<PaymentTransactionData>& prm         = *latestRowOfType.value;
  const std::optional<PaymentTransactionData>& riskManager = *byRiskManager.value;
  if (!riskManager || !prm)
  {
    return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::of(riskManager ? riskManager : prm);
  }

  return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::of(prm->id() < riskManager->id() ? riskManager : prm);
}

/// The row of a payout's status (PayplacePp.cpp:1021-1121); std::nullopt for one today refuses.
std::optional<billing_api::TransactionType> getRowType(billing_api::PayplaceTrxStatus status) noexcept
{
  switch (status)
  {
    case billing_api::PayplaceTrxStatus::Processed:
    case billing_api::PayplaceTrxStatus::PartiallyProcessed:
      // TODO(billing): a partially processed payout would count as paid in full (bug B24); getStatusOf never reads it (B3).
      return billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
    case billing_api::PayplaceTrxStatus::Terminated:
    case billing_api::PayplaceTrxStatus::ProcessFailed:
      return billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider;
    case billing_api::PayplaceTrxStatus::ProcessPending:
      return billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider;
    case billing_api::PayplaceTrxStatus::Expired:
      return billing_api::TransactionType::WithdrawalWebhookExpiredByPaymentProvider;
    case billing_api::PayplaceTrxStatus::Created:
    case billing_api::PayplaceTrxStatus::RefundPending:
    case billing_api::PayplaceTrxStatus::PartiallyRefunded:
    case billing_api::PayplaceTrxStatus::Refunded:
    case billing_api::PayplaceTrxStatus::RefundFailed:
    case billing_api::PayplaceTrxStatus::ChargedBack:
    case billing_api::PayplaceTrxStatus::PartiallyChargedBack:
    case billing_api::PayplaceTrxStatus::Verified:
    case billing_api::PayplaceTrxStatus::VerifyFailed:
    case billing_api::PayplaceTrxStatus::AuthorizePending:
    case billing_api::PayplaceTrxStatus::Authorized:
    case billing_api::PayplaceTrxStatus::AuthorizeFailed:
    case billing_api::PayplaceTrxStatus::VoidPending:
    case billing_api::PayplaceTrxStatus::Voided:
      return std::nullopt;
  }

  return std::nullopt;
}

/// A paid card payout's parts for its receipt (PayplacePp.cpp:1030-1067): each must carry string rrn, approval_code
/// and amount, else the callback is refused with today's deposit codes (payplace.md N20).
boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>> getFiscalPayouts(const PayplaceInvoiceAttributes& attributes) noexcept
{
  std::vector<PayplaceFiscalPayout> payouts;
  if (!attributes.payouts())
  {
    return boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>>::of(payouts);
  }

  for (const PayplacePayoutItem& item : *attributes.payouts())
  {
    if (!item.rrn())
    {
      return boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>>::ofError(
        badRequest(billing_api::DepositErrorCode::DepositNoRrn, "Payout does not contain rrn or type mismatch"));
    }

    if (!item.approval_code())
    {
      return boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>>::ofError(
        badRequest(billing_api::DepositErrorCode::DepositNoApprovalCode, "Payout does not contain approval code or type mismatch"));
    }

    const std::optional<std::int64_t> cents = item.amount() ? getCentsOfDecimalText(*item.amount()) : std::nullopt;
    if (!cents)
    {
      return boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>>::ofError(
        badRequest(billing_api::DepositErrorCode::DepositNoAmountOfMoney, "Payout does not contain amount"));
    }

    // TODO(billing): today a missing currency threw (500) and an unknown one was CurrencyTools' Invalid on the receipt;
    // billing has no such currency, so both refuse the callback.
    const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(item.currency().value_or(""));
    if (!currency)
    {
      return boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>>::ofError(internal("Payout currency is unknown: '" + item.currency().value_or("") + "'"));
    }

    payouts.push_back(expectValid(PayplaceFiscalPayoutValidator::create({
                                    .rrn           = *item.rrn(),
                                    .approval_code = *item.approval_code(),
                                    .funds         = getFiscalFunds(billing_api::MoneyType::RealMoney, *currency, *cents),
                                  }),
                                  "PayplaceFiscalPayout"));
  }

  return boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>>::of(payouts);
}

/// The player's notification of the new row (WithdrawalAPI.cpp:2144-2205).
std::optional<boxpp::ServiceError> notifyWithdrawal(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  // TODO(billing): an expired payout is returned to the player but notified as queued (bug B21); kept. Today: WithdrawalAPI.cpp:2185-2189.
  const billing_api::UpdateBalanceReason reason =
    row.type_id() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider   ? billing_api::UpdateBalanceReason::WithdrawalApproveByPp
    : row.type_id() == billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider ? billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp
                                                                                                : billing_api::UpdateBalanceReason::WithdrawalWebhookQueueByPp;

  return notifyBalance(tx,
                       settings,
                       BalanceUpdated::Fields{
                         .player_id        = row.player_id(),
                         .reason           = reason,
                         .transaction_uuid = row.uuid(),
                         .psp_id           = row.psp_id(),
                         .bonuses_updated  = false,
                       });
}

/// Today's processWithdrawalWebhook from the uuid lookup on (PayplacePp.cpp:937-1243), the payment locked: the new row
/// as stored. A failed conversion is stored too (WithdrawalConversionToPaymentProviderCurrencyFailed), its text in
/// `conversionError`.
boxpp::ServiceResult<PaymentTransactionData> recordPayout(BillingService& billing,
                                                          BillingTx& tx,
                                                          billing_api::PspId psp,
                                                          const PayplaceInvoice& invoice,
                                                          const nlohmann::json& document,
                                                          const std::string& rawBody,
                                                          std::string& conversionError) noexcept
{
  const PayplaceInvoiceAttributes& attributes = *invoice.data().attributes();
  const std::string uuidText                  = attributes.reference_id().value_or("");
  const std::optional<boxpp::Uuid> uuid       = boxpp::Uuid::create(uuidText).value;
  if (!uuid)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }

  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(*uuid);
  if (!latestRowLocked.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }

  const PaymentTransactionData& previous = **latestRowLocked.value;
  // TODO(billing): only a paid payout is final (bug B6 of payplace.md): a second process_failed or expired returns the
  // money again, and a late processed after a decline is refused by the ledger. The lock serialises concurrent
  // duplicates (bug B7), and the ledger's idempotency key ({transaction_id}:{operation}) makes a repeated return of the
  // same payment harmless there; the duplicate status row stays. Today: PayplacePp.cpp:959-962.
  if (previous.type_id() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalAlreadyFinished, "transaction is already finished"));
  }

  const boxpp::ServiceResult<std::optional<PaymentTransactionData>> approval = getApproval(tx, *uuid);
  if (!approval.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*approval.error);
  }

  if (!*approval.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "No initial withdrawal amount found"));
  }

  const std::optional<billing_api::PayplaceTrxStatus> statusOf = getStatusOf(attributes.status());

  // The payout's own row (WithdrawalRequestApprovedByPaymentProvider of this provider): the receipt's gross UAH amount.
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> requested =
    tx.getLatestRowOfType(*uuid, billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider);

  if (!requested.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(requested));
  }

  if (!*requested.value || (*requested.value)->psp_id() != psp)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "No initial withdrawal amount found"));
  }

  const PaymentTransactionData& payoutRow = **requested.value;
  if (payoutRow.currency_id() != billing_api::Currency::UAH)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "Initial withdrawal amount is not in UAH!"));
  }

  if (!statusOf)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus,
                                                                            "Failed to determine payment status - payment status is invalid or empty."));
  }

  const std::optional<billing_api::TransactionType> rowType = getRowType(*statusOf);
  if (!rowType)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus,
                 "Failed to determine payment status. Received status " + attributes.status().value_or("")));
  }

  const bool paid   = *rowType == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
  const bool isCard = psp == billing_api::PspId::PayplaceCard;

  const boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>> payouts =
    paid && isCard ? getFiscalPayouts(attributes) : boxpp::ServiceResult<std::vector<PayplaceFiscalPayout>>::of({});

  if (!payouts.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*payouts.error);
  }

  // The callback's amount is read only for its money config (PayplacePp.cpp:1123-1178); the row moves the approval's.
  const std::optional<std::int64_t> amount            = attributes.amount() ? getWholeMajorCents(*attributes.amount()) : std::optional<std::int64_t>{0};
  const std::string currencyText                      = attributes.currency().value_or("");
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(currencyText);
  const std::optional<billing_api::PspTxId> invoiceId = getInvoiceId(invoice.data().id());
  const billing_api::CentsOrZero fee                  = previous.fee();
  if (!amount || !currency)
  {
    // TODO(billing): today an unknown currency is CurrencyTools' Invalid, whose conversion fails: a row in no currency
    // and a 500; billing has no such currency, so no row.
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(internal(billing_api::WithdrawalErrorCode::WithdrawalCurrencyConversionFailed,
                                                                          "to base currency funds: unknown amount or currency '" + currencyText + "'"));
  }

  const boxpp::ServiceResult<std::int64_t> baseCents = billing.getExchange().toBase(*amount, *currency);
  if (!baseCents.ok())
  {
    // TODO(billing): today the failed conversion returns the callback's amount, in its own currency (UAH), to the player's
    // available balance, though pending holds the base currency's (PayplacePp.cpp:1133-1178); kept: the ledger refuses
    // a return it doesn't hold, and the posting waits in the outbox.
    conversionError = getConversionErrorJson("to base currency funds: " + baseCents.error->message());

    NewPaymentTransactionData::Fields fields =
      payments::getNextRowFields(previous, billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed);

    fields.money_type_id            = billing_api::MoneyType::RealMoney;
    fields.currency_id              = *currency;
    fields.amount                   = getCentsOf(*amount);
    fields.fee                      = fee;
    fields.country_tax              = getZeroOrMore(0);
    fields.psp_id                   = psp;
    fields.player_payment_method_id = std::nullopt;
    fields.psp_transaction_id       = invoiceId;
    fields.request_to_psp           = payments::getPayload(rawBody);
    fields.psp_response             = payments::getPayload(rawBody);
    return appendRow(tx,
                     billing.getSettings(),
                     fields,
                     [](const PaymentTransactionData& row)
                     {
                       return ledger::withdrawalReturned(
                         row, row.amount().value(), billing_api::UpdateBalanceReason::WithdrawalCurrencyToPpCurrencyConversionFail);
                     });
  }

  // The row: the approval's amount in the base currency, the previous row's fee, no tax (PayplacePp.cpp:1180-1237).
  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(previous, *rowType);
  fields.money_type_id                     = billing_api::MoneyType::RealMoney;
  fields.currency_id                       = billing.getExchange().getBaseCurrency();
  fields.amount                            = (*approval.value)->amount();
  fields.fee                               = fee;
  fields.country_tax                       = getZeroOrMore(0);
  fields.psp_id                            = psp;
  fields.player_payment_method_id          = std::nullopt;
  fields.psp_transaction_id                = invoiceId;
  fields.request_to_psp                    = payments::getPayload(rawBody);
  fields.psp_response                      = payments::getPayload(rawBody);

  // TODO(billing): a paid payout takes amount + fee from pending, though the request put only the amount there, and the
  // fee is the provider-currency fee of the payout's row (bugs B22, B23); fees are 0 for Payplace, so it holds; kept.
  // Today: PayplacePp.cpp:1213-1237, BalanceController.cpp:1315-1345.
  const payments::LedgerEffect effect =
    paid ? payments::LedgerEffect(
             [](const PaymentTransactionData& row)
             {
               return ledger::withdrawalPaid(row, row.amount().value() + row.fee().value(), row.fee().value(), 0);
             })
    : *rowType == billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider
      ? payments::LedgerEffect{}
      : payments::LedgerEffect(
          [](const PaymentTransactionData& row)
          {
            return ledger::withdrawalReturned(row, row.amount().value() + row.fee().value(), billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp);
          });

  const boxpp::ServiceResult<PaymentTransactionData> written = appendRow(tx, billing.getSettings(), fields, effect);
  if (!written.ok())
  {
    return written;
  }

  if (const std::optional<boxpp::ServiceError> notNotified = notifyWithdrawal(tx, billing.getSettings(), *written.value))
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*notNotified);
  }

  if (!paid)
  {
    return written;
  }

  // The receipt (IBAN included, unlike deposits; WithdrawalAPI.cpp:2157-2170). TODO(account_service): today the e-mail
  // is read from account_service's tables; here through its API, the payment locked.
  const boxpp::ServiceResult<BillingPlayerProfile> profile = billing.getPlayers().getProfile(previous.player_id());
  if (!profile.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*profile.error);
  }

  const std::optional<PayplacePaymentCard>& card = attributes.payload() ? attributes.payload()->payment_card() : std::nullopt;

  const PayplaceFiscalReceipt receipt =
    expectValid(PayplaceFiscalReceiptValidator::create({
                  .type             = static_cast<std::int32_t>(billing_api::toInt(billing_api::PayplaceFiscalRequestType::Withdraw)),
                  .transaction_uuid = *uuid,
                  .psp              = static_cast<std::int32_t>(billing_api::toInt(psp)),
                  .funds            = getFiscalFunds(payoutRow.money_type_id(), payoutRow.currency_id(), payoutRow.amount().value()),
                  .email            = profile.value->email() ? std::optional<std::string>{std::string(profile.value->email()->value())} : std::nullopt,
                  // Payplace's masked card number of the payout (fields.card_number), card payouts only.
                  .card_number = isCard ? getPayoutCardNumber(document) : std::nullopt,
                  .payment_network =
                    static_cast<std::int32_t>(billing_api::toInt(isCard && card ? getNetwork(card->network()) : billing_api::PayplacePaymentNetwork::Unknown)),
                  .rrn           = std::nullopt,
                  .approval_code = std::nullopt,
                  .payouts       = isCard && attributes.payouts() ? std::optional<std::vector<PayplaceFiscalPayout>>{*payouts.value} : std::nullopt,
                }),
                "PayplaceFiscalReceipt");

  if (const std::optional<boxpp::ServiceError> notQueued = requestFiscalReceipt(tx, billing.getSettings(), receipt))
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*notQueued);
  }

  return written;
}

} // namespace

std::optional<boxpp::ServiceError> recordPayoutCallback(
  BillingService& billing, billing_api::PspId psp, const PayplaceInvoice& invoice, const nlohmann::json& document, const std::string& rawBody) noexcept
{
  // TODO(billing): review — changed from today: the payment is locked (BillingTx::getLatestRowLocked), so of two concurrent
  // callbacks the second sees the first one's row (bug B7: today both could return the money).
  std::string conversionError;

  const boxpp::ServiceResult<PaymentTransactionData> written = billing.getStorage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      return recordPayout(billing, tx, psp, invoice, document, rawBody, conversionError);
    });

  if (!written.ok())
  {
    return written.error;
  }

  if (written.value->type_id() == billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed)
  {
    return internal(billing_api::WithdrawalErrorCode::WithdrawalCurrencyConversionFailed, conversionError);
  }

  return std::nullopt;
}

} // namespace billing::psps::payplace
