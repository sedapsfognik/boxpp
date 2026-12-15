#include "billing/providers/payplace/PayplaceDepositWebhook.hpp"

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
#include "billing/providers/payplace/PayplaceMatches.hpp"
#include "billing/providers/payplace/PayplacePaymentAccounts.hpp"
#include "billing/providers/payplace/PayplacePurposeText.hpp"
#include "billing/providers/payplace/PayplaceRows.hpp"
#include "billing/providers/payplace/PayplaceSignature.hpp"
#include "billing/providers/payplace/PayplaceVariants.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/PayplaceFailureReasonConversions.hpp"
#include "generated/cpp/enums/PayplaceFiscalRequestTypeConversions.hpp"
#include "generated/cpp/enums/PayplacePaymentNetworkConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/account/BillingPlayerProfile.hpp"
#include "generated/cpp/models/providers/PayplaceFiscalReceiptValidator.hpp"
#include "generated/cpp/models/providers/PayplaceInvoiceValidator.hpp"
#include "generated/cpp/models/providers/PayplaceMatchValidator.hpp"

#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/EnumConversions.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::providers::payplace
{

namespace
{

/// Today's {"error": {"code", "description"}} text of a failed conversion (PayplacePp.cpp:491-493).
std::string conversionErrorJson(const std::string& description) noexcept
{
  nlohmann::json error = nlohmann::json::object();
  error["code"]        = static_cast<std::int32_t>(billing_api::DepositErrorCode::DepositCurrencyConversionFailed); // safe: a new object
  error["description"] = description;                                                                               // safe: a new object
  nlohmann::json body  = nlohmann::json::object();
  body["error"]        = error; // safe: a new object
  return body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

bool isWalletOrCard(billing_api::PayplaceService service) noexcept
{
  return service == billing_api::PayplaceService::PaymentCardUahHpp || service == billing_api::PayplaceService::ApplePayUahHpp ||
         service == billing_api::PayplaceService::GooglePayUahHpp;
}

PayplaceMatch verdictOf(std::optional<std::uint8_t> heldAsNumber, std::optional<std::string> commentary) noexcept
{
  return expectValid(PayplaceMatchValidator::create(PayplaceMatch::Fields{
                       .held_as    = heldAsNumber,
                       .commentary = std::move(commentary),
                     }),
                     "PayplaceMatch");
}

/// The row of every status but processed (PayplacePp.cpp:524-750); std::nullopt for a status today refuses.
std::optional<billing_api::TransactionType> rowTypeOf(billing_api::PayplaceTrxStatus status, billing_api::PayplaceResolution resolution) noexcept
{
  switch (status)
  {
    case billing_api::PayplaceTrxStatus::Created:
      return billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider;
    // NOTE (today): refunds change no balance, as a deposit held for a wrong payer changes none (PayplacePp.cpp:534).
    case billing_api::PayplaceTrxStatus::RefundPending:
      return billing_api::TransactionType::DepositWebhookRefundPending;
    case billing_api::PayplaceTrxStatus::Refunded:
      return billing_api::TransactionType::DepositWebhookRefunded;
    case billing_api::PayplaceTrxStatus::PartiallyRefunded:
      return billing_api::TransactionType::DepositWebhookRefundedPartially;
    case billing_api::PayplaceTrxStatus::RefundFailed:
      return billing_api::TransactionType::DepositWebhookRefundFailed;
    case billing_api::PayplaceTrxStatus::VerifyFailed:
    case billing_api::PayplaceTrxStatus::ProcessFailed:
      return resolution == billing_api::PayplaceResolution::Expired ? billing_api::TransactionType::DepositLinkExpired
                                                                    : billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
    // TODO(billing): a verified, process_pending, authorize_pending or created callback of a card deposit appends a row,
    // so its latest row is no longer DepositWebhookAuthPending and chron/payplace_preauth never captures nor voids its
    // hold (bug B14); kept. Today: PayplacePp.cpp:719-733, PayplaceCardPp.cpp:60-78.
    case billing_api::PayplaceTrxStatus::Verified:
    case billing_api::PayplaceTrxStatus::ProcessPending:
      return billing_api::TransactionType::DepositWebhookAwaitFiatSent;
    case billing_api::PayplaceTrxStatus::AuthorizePending:
      return billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    case billing_api::PayplaceTrxStatus::Expired:
      return billing_api::TransactionType::DepositLinkExpired;
    // TODO(billing): authorized, authorize_failed, void_pending, voided, charged_back and partially_charged_back answer
    // 400, normal transitions of a card invoice included (bug B13), and a chargeback is never recorded; kept.
    // Today: PayplacePp.cpp:745-749.
    case billing_api::PayplaceTrxStatus::Invalid:
    case billing_api::PayplaceTrxStatus::Processed:
    case billing_api::PayplaceTrxStatus::ChargedBack:
    case billing_api::PayplaceTrxStatus::PartiallyChargedBack:
    case billing_api::PayplaceTrxStatus::Authorized:
    case billing_api::PayplaceTrxStatus::AuthorizeFailed:
    case billing_api::PayplaceTrxStatus::VoidPending:
    case billing_api::PayplaceTrxStatus::Voided:
    case billing_api::PayplaceTrxStatus::PartiallyProcessed:
    case billing_api::PayplaceTrxStatus::Terminated:
      return std::nullopt;
  }
  return std::nullopt;
}

/// Whether a paid invoice's payer is the player (PayplacePp.cpp:557-702): nothing held, or the row that holds it.
Outcome<PayplaceMatch> paidVerdict(
  billing::Billing& billing, BillingTx& tx, billing_api::PayplaceService service, const PayplaceInvoice& invoice, const BillingPlayerProfile& profile) noexcept
{
  const PayplaceInvoiceAttributes& attributes = *invoice.data().attributes();
  const PayplaceIncluded* customer            = invoice.included() ? boxpp::firstOf(*invoice.included()) : nullptr;
  // TODO(billing): review — changed from today: a missing included or included[0].attributes was undefined behaviour
  // (operator[] on a const JSON, bug B16); here it is today's 400 for an empty one. Today: PayplacePp.cpp:559-566.
  if (customer == nullptr)
  {
    return Outcome<PayplaceMatch>::fail(badRequest(billing_api::DepositErrorCode::DepositInsufficientData, "invalid or missing 'included' field"));
  }
  const std::string name  = customer->attributes() ? trimmed(customer->attributes()->name().value_or("")) : std::string();
  const std::string taxId = customer->attributes() ? customer->attributes()->individual_tax_id().value_or("") : std::string();
  if (name.empty() || taxId.empty())
  {
    return Outcome<PayplaceMatch>::fail(badRequest(billing_api::DepositErrorCode::DepositInsufficientData, "missing full name and/or tax id"));
  }
  // NOTE (today): included[0] is the customer billing created from KYC, so this nearly always passes (payplace.md N11).
  const Outcome<PayplaceMatch> person = personMatch(profile.kyc(), name, taxId);
  if (!person.ok() || person.value->held_as())
  {
    return person;
  }
  // TODO(billing): skip_cardholder_check does nothing: the same check already ran above, unconditionally (bug B5); kept.
  // Today: PayplacePp.cpp:576-613.
  const bool skipCardholder =
    isWalletOrCard(service) && billing.settings().providers().payplace() && billing.settings().providers().payplace()->skip_cardholder_check();
  if (!skipCardholder)
  {
    const Outcome<PayplaceMatch> again = personMatch(profile.kyc(), name, taxId);
    if (!again.ok() || again.value->held_as())
    {
      return again;
    }
  }
  if (service == billing_api::PayplaceService::PaymentCardUahHpp)
  {
    const Outcome<std::vector<KycCardData>> cards = storage::kycCards(tx, profile.player_id());
    if (!cards.ok())
    {
      return Outcome<PayplaceMatch>::fail(*cards.failure);
    }
    return Outcome<PayplaceMatch>::of(cardMatch(attributes, *cards.value));
  }
  if (service == billing_api::PayplaceService::MtbUahInvoice)
  {
    const PayplaceMatch account = accountMatch(profile.kyc(), attributes);
    // TODO(billing): an IBAN deposit held for its payer keeps no commentary: today's `break` comes before it is set
    // (bug B18); kept. Today: PayplacePp.cpp:669-678.
    return Outcome<PayplaceMatch>::of(account.held_as() ? verdictOf(account.held_as(), std::nullopt) : account);
  }
  // Apple Pay and Google Pay: a wallet's card is a token (DPAN), which no verified card matches; the wallet's own
  // device authentication is trusted (PayplacePp.cpp:635-665).
  return Outcome<PayplaceMatch>::of(verdictOf(std::nullopt, std::nullopt));
}

/// The fiscal receipt of an approved card or wallet deposit (PayplacePp.cpp:514-522,640-661,692-700): the paid
/// funds in the provider's currency, Payplace's card mask and network, rrn and approval code.
PayplaceFiscalReceipt depositReceipt(billing_api::PspId provider,
                                     const boxpp::Uuid& uuid,
                                     const PayplaceInvoiceAttributes& attributes,
                                     billing_api::Currency currency,
                                     std::int64_t paidCents,
                                     const std::optional<BillingPlayerProfile>& profile) noexcept
{
  const std::optional<PayplacePaymentCard>& card = attributes.payload() ? attributes.payload()->payment_card() : std::nullopt;
  return expectValid(
    PayplaceFiscalReceiptValidator::create(PayplaceFiscalReceipt::Fields{
      .type             = static_cast<std::int32_t>(billing_api::toInt(billing_api::PayplaceFiscalRequestType::Deposit)),
      .transaction_uuid = uuid,
      .payment_provider = static_cast<std::int32_t>(billing_api::toInt(provider)),
      .funds            = fiscalFunds(billing_api::MoneyType::RealMoney, currency, paidCents),
      .email            = profile && profile->email() ? std::optional<std::string>{std::string(profile->email()->value())} : std::nullopt,
      .card_number      = card ? card->mask() : std::nullopt,
      .payment_network  = static_cast<std::int32_t>(billing_api::toInt(card ? networkOf(card->network()) : billing_api::PayplacePaymentNetwork::Unknown)),
      .rrn              = attributes.rrn(),
      .approval_code    = attributes.approval_code(),
      .payouts          = std::nullopt,
    }),
    "PayplaceFiscalReceipt");
}

/// The player's notification of the new row (DepositAPI.cpp:1783-1906), in the row's transaction.
std::optional<BillingFailure> notifyDeposit(BillingTx& tx,
                                            const BillingSettings& settings,
                                            const PaymentTransactionData& row,
                                            const std::optional<billing_api::PaymentResolution>& resolution,
                                            billing_api::PayplaceFailureReason failureReason) noexcept
{
  const FundsOrZero delta = expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                                          .money_type_id = row.money_type_id(),
                                          .currency_id   = row.currency_id(),
                                          .amount        = zeroOrMore(row.amount().value()),
                                        }),
                                        "FundsOrZero");
  switch (row.type_id())
  {
    case billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider:
      return notifyBalance(tx,
                           settings,
                           BalanceUpdated::Fields{
                             .player_id        = row.player_id(),
                             .reason           = billing_api::UpdateBalanceReason::DepositApproveByPp,
                             .transaction_uuid = row.uuid(),
                             .psp_id           = row.psp_id(),
                             .delta            = delta,
                             .bonuses_updated  = true,
                           });
    case billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider:
      return notifyBalance(tx,
                           settings,
                           BalanceUpdated::Fields{
                             .player_id         = row.player_id(),
                             .reason            = billing_api::UpdateBalanceReason::DepositDeclineByPp,
                             .transaction_uuid  = row.uuid(),
                             .psp_id            = row.psp_id(),
                             .failure_reason_id = static_cast<std::uint32_t>(billing_api::toInt(failureReason)),
                             .resolution_id     = resolution,
                             .bonuses_updated   = false,
                           });
    case billing_api::TransactionType::DepositRefundedByPrmPersonMismatch:
    case billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard:
    case billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount:
      return notifyBalance(tx,
                           settings,
                           BalanceUpdated::Fields{
                             .player_id        = row.player_id(),
                             .reason           = row.type_id() == billing_api::TransactionType::DepositRefundedByPrmPersonMismatch
                                                   ? billing_api::UpdateBalanceReason::DepositRefundedByPrmPersonMismatch
                                                 : row.type_id() == billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard
                                                   ? billing_api::UpdateBalanceReason::DepositRefundedByPrmNonVerifiedCard
                                                   : billing_api::UpdateBalanceReason::DepositRefundedByPrmNonVerifiedAccount,
                             .transaction_uuid = row.uuid(),
                             .psp_id           = row.psp_id(),
                             .delta            = delta,
                             .bonuses_updated  = false,
                           });
    default:
      // The in-flight rows (queued, await fiat, refunds, expired) notify nobody, as today.
      return std::nullopt;
  }
}

/// The row a callback gets once its type is known (PayplacePp.cpp:752-826): the paid amount in the base currency,
/// its balance effect, the account saved, the notification, the fiscal receipt. A failed conversion is stored too
/// (DepositCurrencyConversionFailed), its text in `conversionError`.
Outcome<PaymentTransactionData> appendDepositRow(billing::Billing& billing,
                                                 BillingTx& tx,
                                                 billing_api::PspId provider,
                                                 const PaymentTransactionData& previous,
                                                 const PayplaceInvoice& invoice,
                                                 const std::string& rawBody,
                                                 billing_api::TransactionType type,
                                                 const std::optional<std::string>& commentary,
                                                 const std::optional<BillingPlayerProfile>& profile,
                                                 std::string& conversionError) noexcept
{
  const PayplaceInvoiceAttributes& attributes                          = *invoice.data().attributes();
  const std::optional<billing_api::PaymentResolution> storedResolution = storedResolutionOf(attributes.resolution());
  const billing_api::PayplaceFailureReason failureReason               = failureReasonOf(attributes.failure_reason());
  // What Payplace says was paid, at today's rate (PayplacePp.cpp:752-772, payplace.md N6).
  const std::optional<std::int64_t> paidAmount = paidCents(attributes);
  const std::optional<std::int64_t> fee        = feeCents(attributes);
  if (!paidAmount || !fee)
  {
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::DepositErrorCode::DepositNoAmountOfMoney, "the callback's amount or fee is out of range"));
  }
  const std::string currencyText                      = attributes.currency().value_or("");
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(currencyText);
  if (!currency)
  {
    // TODO(billing): today an unknown currency is CurrencyTools' Invalid, whose conversion fails: a
    // DepositCurrencyConversionFailed row in no currency and a 500; billing has no such currency, so no row.
    return Outcome<PaymentTransactionData>::fail(
      internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, "to base currency funds: unknown currency '" + currencyText + "'"));
  }
  const std::optional<billing_api::PspTxId> invoiceId = invoiceIdOf(invoice.data().id());
  // TODO(billing): the exchange may ask the rate API while the payment is locked (a cache miss).
  const Outcome<std::int64_t> baseCents = billing.exchange().toBase(*paidAmount, *currency);
  if (!baseCents.ok())
  {
    conversionError                          = conversionErrorJson("to base currency funds: " + baseCents.failure->description());
    NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, billing_api::TransactionType::DepositCurrencyConversionFailed);
    fields.money_type_id                     = billing_api::MoneyType::RealMoney;
    fields.currency_id                       = *currency;
    fields.amount                            = centsOf(*paidAmount);
    fields.fee                               = zeroOrMore(0);
    fields.country_tax                       = zeroOrMore(0);
    fields.psp_id                            = provider;
    fields.player_payment_method_id          = std::nullopt;
    fields.payment_provider_transaction_id   = invoiceId;
    fields.request_to_payment_provider       = payments::payload(rawBody);
    fields.payment_provider_response         = payments::payload(rawBody);
    return appendRow(tx, billing.settings(), fields, payments::LedgerEffect{});
  }

  // The row: the callback is stored whole as request and response (payplace.md N19).
  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, type);
  fields.money_type_id                     = billing_api::MoneyType::RealMoney;
  fields.currency_id                       = billing.exchange().baseCurrency();
  fields.amount                            = centsOf(*baseCents.value);
  // TODO(billing): Payplace's fee is in the provider's currency and is stored in the base currency's config without
  // converting (bug B23); kept. Today: PayplacePp.cpp:771-772.
  fields.fee                                    = zeroOrMore(*fee);
  fields.country_tax                            = zeroOrMore(0);
  fields.resolution_id                          = storedResolution;
  fields.psp_id                                 = provider;
  fields.player_payment_method_id               = std::nullopt;
  fields.payment_provider_transaction_id        = invoiceId;
  fields.request_to_payment_provider            = payments::payload(rawBody);
  fields.payment_provider_response              = payments::payload(rawBody);
  fields.commentary                             = commentOf(commentary);
  const bool approved                           = type == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const Outcome<PaymentTransactionData> written = approved ? appendRow(tx,
                                                                       billing.settings(),
                                                                       fields,
                                                                       [](const PaymentTransactionData& row)
                                                                       {
                                                                         return ledger::depositApproved(row, row.amount().value());
                                                                       })
                                                           : appendRow(tx, billing.settings(), fields, payments::LedgerEffect{});
  if (!written.ok())
  {
    return written;
  }
  if (approved)
  {
    if (const std::optional<BillingFailure> notSaved = saveApprovedAccount(tx, provider, previous.player_id(), attributes))
    {
      return Outcome<PaymentTransactionData>::fail(*notSaved);
    }
  }
  if (const std::optional<BillingFailure> notNotified = notifyDeposit(tx, billing.settings(), *written.value, storedResolution, failureReason))
  {
    return Outcome<PaymentTransactionData>::fail(*notNotified);
  }
  // TODO(billing): review — changed from today: today an approved IBAN deposit skips its fiscal receipt and falls
  // through into the decline's case, so the credited player is also told the deposit was declined (bug B4, the core
  // notes' B6); here it notifies the approval only. Today: DepositAPI.cpp:1797-1814.
  if (approved && provider != billing_api::PspId::PayplaceIban)
  {
    const PayplaceFiscalReceipt receipt = depositReceipt(provider, previous.uuid(), attributes, *currency, *paidAmount, profile);
    if (const std::optional<BillingFailure> notQueued = requestFiscalReceipt(tx, billing.settings(), receipt))
    {
      return Outcome<PaymentTransactionData>::fail(*notQueued);
    }
  }
  return written;
}

/// Today's processDepositWebhook from the uuid lookup on (PayplacePp.cpp:403-826), the payment locked: the new row as
/// stored. A failed conversion is stored too (DepositCurrencyConversionFailed), its text in `conversionError`.
Outcome<PaymentTransactionData> recordDeposit(billing::Billing& billing,
                                              BillingTx& tx,
                                              billing_api::PspId provider,
                                              billing_api::PayplaceService service,
                                              const PayplaceInvoice& invoice,
                                              const std::string& rawBody,
                                              std::string& conversionError) noexcept
{
  const PayplaceInvoiceAttributes& attributes = *invoice.data().attributes();
  const std::string uuidText                  = attributes.reference_id().value_or("");
  const std::optional<boxpp::Uuid> uuid       = boxpp::Uuid::create(uuidText).value;
  if (!uuid)
  {
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, *uuid);
  if (!latest.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*latest.failure);
  }
  if (!*latest.value)
  {
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }
  const PaymentTransactionData& previous = **latest.value;
  // The duplicate guard (PayplacePp.cpp:426-438). TODO(billing): after approval every callback is refused, so a refund or
  // chargeback of a credited deposit is never recorded (bug B12); kept.
  const billing_api::TransactionType previousType = previous.type_id();
  if (previousType == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider ||
      previousType == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider || previousType == billing_api::TransactionType::DepositLinkExpired)
  {
    return Outcome<PaymentTransactionData>::fail(badRequest(billing_api::DepositErrorCode::DepositAlreadyFinished, "transaction is already finished"));
  }
  if (previousType == billing_api::TransactionType::DepositRefundedByPrmPersonMismatch ||
      previousType == billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard ||
      previousType == billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount)
  {
    return Outcome<PaymentTransactionData>::fail(badRequest(billing_api::DepositErrorCode::DepositAlreadyFinished, "transaction is already refunded"));
  }

  const billing_api::PayplaceTrxStatus status      = statusOf(attributes.status());
  const billing_api::PayplaceResolution resolution = resolutionOf(attributes.resolution());
  const bool paid                                  = status == billing_api::PayplaceTrxStatus::Processed;

  if (status == billing_api::PayplaceTrxStatus::Invalid)
  {
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "Failed to determine payment status - payment status is invalid or empty."));
  }
  const std::optional<billing_api::TransactionType> plainType = rowTypeOf(status, resolution);
  if (!paid && !plainType)
  {
    return Outcome<PaymentTransactionData>::fail(badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus,
                                                            "Failed to determine payment status. Received status: " + attributes.status().value_or("")));
  }

  if (!paid)
  {
    return appendDepositRow(billing, tx, provider, previous, invoice, rawBody, *plainType, std::nullopt, std::nullopt, conversionError);
  }
  // A paid invoice: whose money it is. TODO(account_service): today KYC is read from account_service's tables; here
  // through its API, inside the payment's transaction (the lock is held for the call).
  const Outcome<BillingPlayerProfile> profile = billing.players().profile(previous.player_id());
  if (!profile.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*profile.failure);
  }
  const Outcome<PayplaceMatch> verdict = paidVerdict(billing, tx, service, invoice, *profile.value);
  if (!verdict.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*verdict.failure);
  }
  return appendDepositRow(billing,
                          tx,
                          provider,
                          previous,
                          invoice,
                          rawBody,
                          heldAs(*verdict.value).value_or(billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider),
                          verdict.value->commentary(),
                          *profile.value,
                          conversionError);
}

} // namespace

std::optional<BillingFailure> depositWebhook(billing::Billing& billing, const boxpp::HttpRequest& request) noexcept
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
  const std::optional<std::string> serviceId       = relationshipId(document, "payment-service");
  const billing_api::PayplaceService service       = serviceId ? serviceOf(*serviceId) : billing_api::PayplaceService::Invalid;
  const std::optional<billing_api::PspId> provider = depositProviderOf(service);
  if (!provider)
  {
    return badRequest("Unimplemented or unprocessable Payplace service provided: " + serviceId.value_or(""));
  }
  const std::optional<PayplaceSettings>& settings = billing.settings().providers().payplace();
  if (!settings)
  {
    return internal("Payplace is not configured (providers.payplace)");
  }
  if (!signatureMatches(*signature, accountsOf(*settings, *provider).payin().private_api_key(), request.body()))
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

  // The payment is locked (storage::latestRowLocked), so of two concurrent callbacks the second sees the first one's
  // row. TODO(billing): review — changed from today: today's lookup takes no lock (bug B7), so two could both credit.
  std::string conversionError;
  const Outcome<PaymentTransactionData> written = billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      return recordDeposit(billing, tx, *provider, service, *invoice.model, request.body(), conversionError);
    });
  if (!written.ok())
  {
    return written.failure;
  }
  if (written.value->type_id() == billing_api::TransactionType::DepositCurrencyConversionFailed)
  {
    return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, conversionError);
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), written.value->uuid());
  return std::nullopt;
}

} // namespace billing::providers::payplace
