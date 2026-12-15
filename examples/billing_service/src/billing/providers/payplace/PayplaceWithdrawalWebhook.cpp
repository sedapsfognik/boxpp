#include "billing/providers/payplace/PayplaceWithdrawalWebhook.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/payplace/PayplaceAmounts.hpp"
#include "billing/providers/payplace/PayplaceCallbackFields.hpp"
#include "billing/providers/payplace/PayplaceCodes.hpp"
#include "billing/providers/payplace/PayplaceFiscal.hpp"
#include "billing/providers/payplace/PayplaceRows.hpp"
#include "billing/providers/payplace/PayplaceSignature.hpp"
#include "billing/providers/payplace/PayplaceVariants.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/PayplaceFiscalRequestTypeConversions.hpp"
#include "generated/cpp/enums/PayplacePaymentNetworkConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/account/BillingPlayerProfile.hpp"
#include "generated/cpp/models/providers/PayplaceFiscalPayoutValidator.hpp"
#include "generated/cpp/models/providers/PayplaceFiscalReceiptValidator.hpp"
#include "generated/cpp/models/providers/PayplaceInvoiceValidator.hpp"

#include <string>
#include <vector>

#include <boxpp/EnumConversions.hpp>
#include <nlohmann/json.hpp>

namespace billing::providers::payplace
{

namespace
{

/// Today's {"error": {"code", "description"}} text of a failed conversion (PayplacePp.cpp:1162-1166).
std::string conversionErrorJson(const std::string& description) noexcept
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
Outcome<std::optional<PaymentTransactionData>> approvalOf(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> byPrm = storage::latestRowOfType(tx, uuid, billing_api::TransactionType::WithdrawalApprovedByPrm);
  if (!byPrm.ok())
  {
    return byPrm;
  }
  const Outcome<std::optional<PaymentTransactionData>> byRiskManager =
    storage::latestRowOfType(tx, uuid, billing_api::TransactionType::WithdrawalApprovedByRiskManager);
  if (!byRiskManager.ok() || !*byRiskManager.value)
  {
    return !byRiskManager.ok() ? byRiskManager : byPrm;
  }
  if (!*byPrm.value)
  {
    return byRiskManager;
  }
  return (*byPrm.value)->id() < (*byRiskManager.value)->id() ? byRiskManager : byPrm;
}

/// The row of a payout's status (PayplacePp.cpp:1021-1121); std::nullopt for one today refuses.
std::optional<billing_api::TransactionType> rowTypeOf(billing_api::PayplaceTrxStatus status) noexcept
{
  switch (status)
  {
    case billing_api::PayplaceTrxStatus::Processed:
    case billing_api::PayplaceTrxStatus::PartiallyProcessed:
      // TODO(billing): a partially processed payout would count as paid in full (bug B24); statusOf never reads it (B3).
      return billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
    case billing_api::PayplaceTrxStatus::Terminated:
    case billing_api::PayplaceTrxStatus::ProcessFailed:
      return billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider;
    case billing_api::PayplaceTrxStatus::ProcessPending:
      return billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider;
    case billing_api::PayplaceTrxStatus::Expired:
      return billing_api::TransactionType::WithdrawalWebhookExpiredByPaymentProvider;
    case billing_api::PayplaceTrxStatus::Invalid:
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
Outcome<std::vector<PayplaceFiscalPayout>> fiscalPayoutsOf(const PayplaceInvoiceAttributes& attributes) noexcept
{
  std::vector<PayplaceFiscalPayout> payouts;
  if (!attributes.payouts())
  {
    return Outcome<std::vector<PayplaceFiscalPayout>>::of(payouts);
  }
  for (const PayplacePayoutItem& item : *attributes.payouts())
  {
    if (!item.rrn())
    {
      return Outcome<std::vector<PayplaceFiscalPayout>>::fail(
        badRequest(billing_api::DepositErrorCode::DepositNoRrn, "Payout does not contain rrn or type mismatch"));
    }
    if (!item.approval_code())
    {
      return Outcome<std::vector<PayplaceFiscalPayout>>::fail(
        badRequest(billing_api::DepositErrorCode::DepositNoApprovalCode, "Payout does not contain approval code or type mismatch"));
    }
    const std::optional<std::int64_t> cents = item.amount() ? centsOfDecimalText(*item.amount()) : std::nullopt;
    if (!cents)
    {
      return Outcome<std::vector<PayplaceFiscalPayout>>::fail(
        badRequest(billing_api::DepositErrorCode::DepositNoAmountOfMoney, "Payout does not contain amount"));
    }
    // TODO(billing): today a missing currency threw (500) and an unknown one was CurrencyTools' Invalid on the receipt;
    // billing has no such currency, so both refuse the callback.
    const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(item.currency().value_or(""));
    if (!currency)
    {
      return Outcome<std::vector<PayplaceFiscalPayout>>::fail(internal("Payout currency is unknown: '" + item.currency().value_or("") + "'"));
    }
    payouts.push_back(expectValid(PayplaceFiscalPayoutValidator::create(PayplaceFiscalPayout::Fields{
                                    .rrn           = *item.rrn(),
                                    .approval_code = *item.approval_code(),
                                    .funds         = fiscalFunds(billing_api::MoneyType::RealMoney, *currency, *cents),
                                  }),
                                  "PayplaceFiscalPayout"));
  }
  return Outcome<std::vector<PayplaceFiscalPayout>>::of(payouts);
}

/// The player's notification of the new row (WithdrawalAPI.cpp:2144-2205).
std::optional<BillingFailure> notifyWithdrawal(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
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
Outcome<PaymentTransactionData> recordPayout(billing::Billing& billing,
                                             BillingTx& tx,
                                             billing_api::PspId provider,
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
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, *uuid);
  if (!latest.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*latest.failure);
  }
  if (!*latest.value)
  {
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }
  const PaymentTransactionData& previous = **latest.value;
  // TODO(billing): only a paid payout is final (bug B6 of payplace.md): a second process_failed or expired returns the
  // money again, and a late processed after a decline is refused by the ledger. The lock serialises concurrent
  // duplicates (bug B7), and the ledger's idempotency key ({transaction_id}:{operation}) makes a repeated return of the
  // same payment harmless there; the duplicate status row stays. Today: PayplacePp.cpp:959-962.
  if (previous.type_id() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
  {
    return Outcome<PaymentTransactionData>::fail(badRequest(billing_api::WithdrawalErrorCode::WithdrawalAlreadyFinished, "transaction is already finished"));
  }
  const Outcome<std::optional<PaymentTransactionData>> approval = approvalOf(tx, *uuid);
  if (!approval.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*approval.failure);
  }
  if (!*approval.value)
  {
    return Outcome<PaymentTransactionData>::fail(internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "No initial withdrawal amount found"));
  }
  const billing_api::PayplaceTrxStatus status = statusOf(attributes.status());
  // The payout's own row (WithdrawalRequestApprovedByPaymentProvider of this provider): the receipt's gross UAH amount.
  const Outcome<std::optional<PaymentTransactionData>> requested =
    storage::latestRowOfType(tx, *uuid, billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider);
  if (!requested.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*requested.failure);
  }
  if (!*requested.value || (*requested.value)->psp_id() != provider)
  {
    return Outcome<PaymentTransactionData>::fail(internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "No initial withdrawal amount found"));
  }
  const PaymentTransactionData& payoutRow = **requested.value;
  if (payoutRow.currency_id() != billing_api::Currency::UAH)
  {
    return Outcome<PaymentTransactionData>::fail(
      internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "Initial withdrawal amount is not in UAH!"));
  }
  if (status == billing_api::PayplaceTrxStatus::Invalid)
  {
    return Outcome<PaymentTransactionData>::fail(badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus,
                                                            "Failed to determine payment status - payment status is invalid or empty."));
  }
  const std::optional<billing_api::TransactionType> type = rowTypeOf(status);
  if (!type)
  {
    return Outcome<PaymentTransactionData>::fail(badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus,
                                                            "Failed to determine payment status. Received status " + attributes.status().value_or("")));
  }
  const bool paid   = *type == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
  const bool isCard = provider == billing_api::PspId::PayplaceCard;
  const Outcome<std::vector<PayplaceFiscalPayout>> payouts =
    paid && isCard ? fiscalPayoutsOf(attributes) : Outcome<std::vector<PayplaceFiscalPayout>>::of(std::vector<PayplaceFiscalPayout>{});
  if (!payouts.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*payouts.failure);
  }

  // The callback's amount is read only for its money config (PayplacePp.cpp:1123-1178); the row moves the approval's.
  const std::optional<std::int64_t> amount            = attributes.amount() ? wholeMajorCents(*attributes.amount()) : std::optional<std::int64_t>{0};
  const std::string currencyText                      = attributes.currency().value_or("");
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(currencyText);
  const std::optional<billing_api::PspTxId> invoiceId = invoiceIdOf(invoice.data().id());
  const billing_api::CentsOrZero fee                  = previous.fee();
  if (!amount || !currency)
  {
    // TODO(billing): today an unknown currency is CurrencyTools' Invalid, whose conversion fails: a row in no currency
    // and a 500; billing has no such currency, so no row.
    return Outcome<PaymentTransactionData>::fail(internal(billing_api::WithdrawalErrorCode::WithdrawalCurrencyConversionFailed,
                                                          "to base currency funds: unknown amount or currency '" + currencyText + "'"));
  }
  const Outcome<std::int64_t> baseCents = billing.exchange().toBase(*amount, *currency);
  if (!baseCents.ok())
  {
    // TODO(billing): today the failed conversion returns the callback's amount, in its own currency (UAH), to the player's
    // available balance, though pending holds the base currency's (PayplacePp.cpp:1133-1178); kept: the ledger refuses
    // a return it doesn't hold, and the posting waits in the outbox.
    conversionError = conversionErrorJson("to base currency funds: " + baseCents.failure->description());
    NewPaymentTransactionData::Fields fields =
      payments::nextRowFields(previous, billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed);
    fields.money_type_id                   = billing_api::MoneyType::RealMoney;
    fields.currency_id                     = *currency;
    fields.amount                          = centsOf(*amount);
    fields.fee                             = fee;
    fields.country_tax                     = zeroOrMore(0);
    fields.psp_id                          = provider;
    fields.player_payment_method_id        = std::nullopt;
    fields.payment_provider_transaction_id = invoiceId;
    fields.request_to_payment_provider     = payments::payload(rawBody);
    fields.payment_provider_response       = payments::payload(rawBody);
    return appendRow(tx,
                     billing.settings(),
                     fields,
                     [](const PaymentTransactionData& row)
                     {
                       return ledger::withdrawalReturned(
                         row, row.amount().value(), billing_api::UpdateBalanceReason::WithdrawalCurrencyToPpCurrencyConversionFail);
                     });
  }

  // The row: the approval's amount in the base currency, the previous row's fee, no tax (PayplacePp.cpp:1180-1237).
  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, *type);
  fields.money_type_id                     = billing_api::MoneyType::RealMoney;
  fields.currency_id                       = billing.exchange().baseCurrency();
  fields.amount                            = (*approval.value)->amount();
  fields.fee                               = fee;
  fields.country_tax                       = zeroOrMore(0);
  fields.psp_id                            = provider;
  fields.player_payment_method_id          = std::nullopt;
  fields.payment_provider_transaction_id   = invoiceId;
  fields.request_to_payment_provider       = payments::payload(rawBody);
  fields.payment_provider_response         = payments::payload(rawBody);
  // TODO(billing): a paid payout takes amount + fee from pending, though the request put only the amount there, and the
  // fee is the provider-currency fee of the payout's row (bugs B22, B23); fees are 0 for Payplace, so it holds; kept.
  // Today: PayplacePp.cpp:1213-1237, BalanceController.cpp:1315-1345.
  const payments::LedgerEffect effect =
    paid ? payments::LedgerEffect(
             [](const PaymentTransactionData& row)
             {
               return ledger::withdrawalPaid(row, row.amount().value() + row.fee().value(), row.fee().value(), 0);
             })
    : *type == billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider
      ? payments::LedgerEffect{}
      : payments::LedgerEffect(
          [](const PaymentTransactionData& row)
          {
            return ledger::withdrawalReturned(row, row.amount().value() + row.fee().value(), billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp);
          });
  const Outcome<PaymentTransactionData> written = appendRow(tx, billing.settings(), fields, effect);
  if (!written.ok())
  {
    return written;
  }
  if (const std::optional<BillingFailure> notNotified = notifyWithdrawal(tx, billing.settings(), *written.value))
  {
    return Outcome<PaymentTransactionData>::fail(*notNotified);
  }
  if (!paid)
  {
    return written;
  }
  // The receipt (IBAN included, unlike deposits; WithdrawalAPI.cpp:2157-2170). TODO(account_service): today the e-mail
  // is read from account_service's tables; here through its API, the payment locked.
  const Outcome<BillingPlayerProfile> profile = billing.players().profile(previous.player_id());
  if (!profile.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*profile.failure);
  }
  const std::optional<PayplacePaymentCard>& card = attributes.payload() ? attributes.payload()->payment_card() : std::nullopt;
  const PayplaceFiscalReceipt receipt =
    expectValid(PayplaceFiscalReceiptValidator::create(PayplaceFiscalReceipt::Fields{
                  .type             = static_cast<std::int32_t>(billing_api::toInt(billing_api::PayplaceFiscalRequestType::Withdraw)),
                  .transaction_uuid = *uuid,
                  .payment_provider = static_cast<std::int32_t>(billing_api::toInt(provider)),
                  .funds            = fiscalFunds(payoutRow.money_type_id(), payoutRow.currency_id(), payoutRow.amount().value()),
                  .email            = profile.value->email() ? std::optional<std::string>{std::string(profile.value->email()->value())} : std::nullopt,
                  // Payplace's masked card number of the payout (fields.card_number), card payouts only.
                  .card_number = isCard ? payoutCardNumber(document) : std::nullopt,
                  .payment_network =
                    static_cast<std::int32_t>(billing_api::toInt(isCard && card ? networkOf(card->network()) : billing_api::PayplacePaymentNetwork::Unknown)),
                  .rrn           = std::nullopt,
                  .approval_code = std::nullopt,
                  .payouts       = isCard && attributes.payouts() ? std::optional<std::vector<PayplaceFiscalPayout>>{*payouts.value} : std::nullopt,
                }),
                "PayplaceFiscalReceipt");
  if (const std::optional<BillingFailure> notQueued = requestFiscalReceipt(tx, billing.settings(), receipt))
  {
    return Outcome<PaymentTransactionData>::fail(*notQueued);
  }
  return written;
}

} // namespace

std::optional<BillingFailure> withdrawalWebhook(billing::Billing& billing, const boxpp::HttpRequest& request) noexcept
{
  const std::optional<std::string_view> signature = request.header("x-signature");
  if (!signature)
  {
    return badRequest("Invalid Payplace header provided - no 'x-signature' is found");
  }
  // The body is read once untrusted, only to pick the key (payplace.md N1).
  const nlohmann::json document = nlohmann::json::parse(request.body(), nullptr, false);
  if (document.is_discarded())
  {
    // TODO(billing): review — changed from today: a body that isn't JSON threw (500); here it is a 400.
    return badRequest("Invalid JSON received from Payplace");
  }
  const std::optional<std::string> serviceId       = relationshipId(document, "payout-service");
  const std::optional<billing_api::PspId> provider = withdrawalProviderOf(serviceId ? serviceOf(*serviceId) : billing_api::PayplaceService::Invalid);
  if (!provider)
  {
    return badRequest("Unimplemented or unprocessable Payplace service provided: " + serviceId.value_or(""));
  }
  const std::optional<PayplaceSettings>& settings = billing.settings().providers().payplace();
  if (!settings)
  {
    return internal("Payplace is not configured (providers.payplace)");
  }
  if (!signatureMatches(*signature, accountsOf(*settings, *provider).payout().private_api_key(), request.body()))
  {
    return badRequest("Signature check failed");
  }

  const boxpp::CreateResult<PayplaceInvoice> invoice = modelOfJson<PayplaceInvoice, PayplaceInvoiceValidator>(request.body());
  if (!invoice.model)
  {
    // TODO(billing): today a field of an unexpected type answered 500 or was read as its default; here the callback
    // is refused with the validator's words.
    return badRequest("missing 'data': " + invoice.error.value_or(""));
  }
  if (!invoice.model->data().attributes())
  {
    return badRequest("missing 'attributes' in 'data'");
  }

  // TODO(billing): review — changed from today: the payment is locked (storage::latestRowLocked), so of two concurrent
  // callbacks the second sees the first one's row (bug B7: today both could return the money).
  std::string conversionError;
  const Outcome<PaymentTransactionData> written = billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      return recordPayout(billing, tx, *provider, *invoice.model, document, request.body(), conversionError);
    });
  if (!written.ok())
  {
    return written.failure;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), written.value->uuid());
  if (written.value->type_id() == billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed)
  {
    return internal(billing_api::WithdrawalErrorCode::WithdrawalCurrencyConversionFailed, conversionError);
  }
  return std::nullopt;
}

} // namespace billing::providers::payplace
