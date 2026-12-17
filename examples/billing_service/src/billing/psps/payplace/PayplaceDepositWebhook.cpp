#include "billing/psps/payplace/PayplaceDepositWebhook.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/psps/payplace/PayplaceAmounts.hpp"
#include "billing/psps/payplace/PayplaceCallbackFields.hpp"
#include "billing/psps/payplace/PayplaceCodes.hpp"
#include "billing/psps/payplace/PayplaceFiscal.hpp"
#include "billing/psps/payplace/PayplaceMatches.hpp"
#include "billing/psps/payplace/PayplacePaymentAccounts.hpp"
#include "billing/psps/payplace/PayplacePurposeText.hpp"
#include "billing/psps/payplace/PayplaceRows.hpp"
#include "billing/psps/payplace/PayplaceVariants.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/PayplaceFailureReasonConversions.hpp"
#include "generated/cpp/enums/PayplaceFiscalRequestTypeConversions.hpp"
#include "generated/cpp/enums/PayplacePaymentNetworkConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/account/BillingPlayerProfile.hpp"
#include "generated/cpp/models/psps/PayplaceFiscalReceiptValidator.hpp"
#include "generated/cpp/models/psps/PayplaceMatchValidator.hpp"

#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/EnumConversions.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::psps::payplace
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
  return expectValid(PayplaceMatchValidator::create({
                       .held_as    = heldAsNumber,
                       .commentary = std::move(commentary),
                     }),
                     "PayplaceMatch");
}

/// The row of every status but processed (PayplacePp.cpp:524-750); std::nullopt for a status today refuses.
std::optional<billing_api::TransactionType> rowTypeOf(billing_api::PayplaceTrxStatus status,
                                                      const std::optional<billing_api::PayplaceResolution>& resolution) noexcept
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
boxpp::ServiceResult<PayplaceMatch> paidVerdict(
  BillingService& billing, BillingTx& tx, billing_api::PayplaceService service, const PayplaceInvoice& invoice, const BillingPlayerProfile& profile) noexcept
{
  const PayplaceInvoiceAttributes& attributes = *invoice.data().attributes();
  const PayplaceIncluded* customer            = invoice.included() ? boxpp::firstOf(*invoice.included()) : nullptr;
  // TODO(billing): review — changed from today: a missing included or included[0].attributes was undefined behaviour
  // (operator[] on a const JSON, bug B16); here it is today's 400 for an empty one. Today: PayplacePp.cpp:559-566.
  if (customer == nullptr)
  {
    return boxpp::ServiceResult<PayplaceMatch>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositInsufficientData, "invalid or missing 'included' field"));
  }

  const std::string name  = customer->attributes() ? trimmed(customer->attributes()->name().value_or("")) : std::string();
  const std::string taxId = customer->attributes() ? customer->attributes()->individual_tax_id().value_or("") : std::string();
  if (name.empty() || taxId.empty())
  {
    return boxpp::ServiceResult<PayplaceMatch>::ofError(badRequest(billing_api::DepositErrorCode::DepositInsufficientData, "missing full name and/or tax id"));
  }

  // NOTE (today): included[0] is the customer billing created from KYC, so this nearly always passes (payplace.md N11).
  const boxpp::ServiceResult<PayplaceMatch> person = personMatch(profile.kyc(), name, taxId);
  if (!person.ok() || person.value->held_as())
  {
    return person;
  }

  // TODO(billing): skip_cardholder_check does nothing: the same check already ran above, unconditionally (bug B5); kept.
  // Today: PayplacePp.cpp:576-613.
  const bool skipCardholder = isWalletOrCard(service) && billing.settings().psps().payplace() && billing.settings().psps().payplace()->skip_cardholder_check();
  if (!skipCardholder)
  {
    const boxpp::ServiceResult<PayplaceMatch> again = personMatch(profile.kyc(), name, taxId);
    if (!again.ok() || again.value->held_as())
    {
      return again;
    }
  }

  if (service == billing_api::PayplaceService::PaymentCardUahHpp)
  {
    const boxpp::StorageResult<std::vector<KycCardData>> cards = tx.kycCards(profile.player_id());
    if (!cards.ok())
    {
      return boxpp::ServiceResult<PayplaceMatch>::ofError(boxpp::errorOf(cards));
    }

    return boxpp::ServiceResult<PayplaceMatch>::of(cardMatch(attributes, *cards.value));
  }

  if (service == billing_api::PayplaceService::MtbUahInvoice)
  {
    const PayplaceMatch account = accountMatch(profile.kyc(), attributes);
    // TODO(billing): an IBAN deposit held for its payer keeps no commentary: today's `break` comes before it is set
    // (bug B18); kept. Today: PayplacePp.cpp:669-678.
    return boxpp::ServiceResult<PayplaceMatch>::of(account.held_as() ? verdictOf(account.held_as(), std::nullopt) : account);
  }

  // Apple Pay and Google Pay: a wallet's card is a token (DPAN), which no verified card matches; the wallet's own
  // device authentication is trusted (PayplacePp.cpp:635-665).
  return boxpp::ServiceResult<PayplaceMatch>::of(verdictOf(std::nullopt, std::nullopt));
}

/// The fiscal receipt of an approved card or wallet deposit (PayplacePp.cpp:514-522,640-661,692-700): the paid
/// funds in the provider's currency, Payplace's card mask and network, rrn and approval code.
PayplaceFiscalReceipt depositReceipt(billing_api::PspId psp,
                                     const boxpp::Uuid& uuid,
                                     const PayplaceInvoiceAttributes& attributes,
                                     billing_api::Currency currency,
                                     std::int64_t paidCents,
                                     const std::optional<BillingPlayerProfile>& profile) noexcept
{
  const std::optional<PayplacePaymentCard>& card = attributes.payload() ? attributes.payload()->payment_card() : std::nullopt;
  return expectValid(
    PayplaceFiscalReceiptValidator::create({
      .type             = static_cast<std::int32_t>(billing_api::toInt(billing_api::PayplaceFiscalRequestType::Deposit)),
      .transaction_uuid = uuid,
      .psp              = static_cast<std::int32_t>(billing_api::toInt(psp)),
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
std::optional<boxpp::ServiceError> notifyDeposit(BillingTx& tx,
                                                 const BillingSettings& settings,
                                                 const PaymentTransactionData& row,
                                                 const std::optional<billing_api::PaymentResolution>& resolution,
                                                 billing_api::PayplaceFailureReason failureReason) noexcept
{
  const FundsOrZero delta = expectValid(FundsOrZeroValidator::create({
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
boxpp::ServiceResult<PaymentTransactionData> appendDepositRow(BillingService& billing,
                                                              BillingTx& tx,
                                                              billing_api::PspId psp,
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
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositNoAmountOfMoney, "the callback's amount or fee is out of range"));
  }

  const std::string currencyText                      = attributes.currency().value_or("");
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(currencyText);
  if (!currency)
  {
    // TODO(billing): today an unknown currency is CurrencyTools' Invalid, whose conversion fails: a
    // DepositCurrencyConversionFailed row in no currency and a 500; billing has no such currency, so no row.
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, "to base currency funds: unknown currency '" + currencyText + "'"));
  }

  const std::optional<billing_api::PspTxId> invoiceId = invoiceIdOf(invoice.data().id());
  // TODO(billing): the exchange may ask the rate API while the payment is locked (a cache miss).
  const boxpp::ServiceResult<std::int64_t> baseCents = billing.exchange().toBase(*paidAmount, *currency);
  if (!baseCents.ok())
  {
    conversionError                          = conversionErrorJson("to base currency funds: " + baseCents.error->message());
    NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, billing_api::TransactionType::DepositCurrencyConversionFailed);
    fields.money_type_id                     = billing_api::MoneyType::RealMoney;
    fields.currency_id                       = *currency;
    fields.amount                            = centsOf(*paidAmount);
    fields.fee                               = zeroOrMore(0);
    fields.country_tax                       = zeroOrMore(0);
    fields.psp_id                            = psp;
    fields.player_payment_method_id          = std::nullopt;
    fields.psp_transaction_id                = invoiceId;
    fields.request_to_psp                    = payments::payload(rawBody);
    fields.psp_response                      = payments::payload(rawBody);
    return appendRow(tx, billing.settings(), fields, payments::LedgerEffect{});
  }

  // The row: the callback is stored whole as request and response (payplace.md N19).
  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, type);
  fields.money_type_id                     = billing_api::MoneyType::RealMoney;
  fields.currency_id                       = billing.exchange().baseCurrency();
  fields.amount                            = centsOf(*baseCents.value);
  // TODO(billing): Payplace's fee is in the provider's currency and is stored in the base currency's config without
  // converting (bug B23); kept. Today: PayplacePp.cpp:771-772.
  fields.fee                                                 = zeroOrMore(*fee);
  fields.country_tax                                         = zeroOrMore(0);
  fields.resolution_id                                       = storedResolution;
  fields.psp_id                                              = psp;
  fields.player_payment_method_id                            = std::nullopt;
  fields.psp_transaction_id                                  = invoiceId;
  fields.request_to_psp                                      = payments::payload(rawBody);
  fields.psp_response                                        = payments::payload(rawBody);
  fields.commentary                                          = commentOf(commentary);
  const bool approved                                        = type == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const boxpp::ServiceResult<PaymentTransactionData> written = approved ? appendRow(tx,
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
    if (const std::optional<boxpp::ServiceError> notSaved = saveApprovedAccount(tx, psp, previous.player_id(), attributes))
    {
      return boxpp::ServiceResult<PaymentTransactionData>::ofError(*notSaved);
    }
  }

  if (const std::optional<boxpp::ServiceError> notNotified = notifyDeposit(tx, billing.settings(), *written.value, storedResolution, failureReason))
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*notNotified);
  }

  // TODO(billing): review — changed from today: today an approved IBAN deposit skips its fiscal receipt and falls
  // through into the decline's case, so the credited player is also told the deposit was declined (bug B4, the core
  // notes' B6); here it notifies the approval only. Today: DepositAPI.cpp:1797-1814.
  if (approved && psp != billing_api::PspId::PayplaceIban)
  {
    const PayplaceFiscalReceipt receipt = depositReceipt(psp, previous.uuid(), attributes, *currency, *paidAmount, profile);
    if (const std::optional<boxpp::ServiceError> notQueued = requestFiscalReceipt(tx, billing.settings(), receipt))
    {
      return boxpp::ServiceResult<PaymentTransactionData>::ofError(*notQueued);
    }
  }

  return written;
}

/// Today's processDepositWebhook from the uuid lookup on (PayplacePp.cpp:403-826), the payment locked: the new row as
/// stored. A failed conversion is stored too (DepositCurrencyConversionFailed), its text in `conversionError`.
boxpp::ServiceResult<PaymentTransactionData> recordDeposit(BillingService& billing,
                                                           BillingTx& tx,
                                                           billing_api::PspId psp,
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
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }

  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(*uuid);
  if (!latest.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(latest));
  }

  if (!*latest.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }

  const PaymentTransactionData& previous = **latest.value;
  // The duplicate guard (PayplacePp.cpp:426-438). TODO(billing): after approval every callback is refused, so a refund or
  // chargeback of a credited deposit is never recorded (bug B12); kept.
  const billing_api::TransactionType previousType = previous.type_id();
  if (previousType == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider ||
      previousType == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider || previousType == billing_api::TransactionType::DepositLinkExpired)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositAlreadyFinished, "transaction is already finished"));
  }

  if (previousType == billing_api::TransactionType::DepositRefundedByPrmPersonMismatch ||
      previousType == billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard ||
      previousType == billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositAlreadyFinished, "transaction is already refunded"));
  }

  const std::optional<billing_api::PayplaceTrxStatus> status      = statusOf(attributes.status());
  const std::optional<billing_api::PayplaceResolution> resolution = resolutionOf(attributes.resolution());

  if (!status)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "Failed to determine payment status - payment status is invalid or empty."));
  }

  const bool paid                                             = *status == billing_api::PayplaceTrxStatus::Processed;
  const std::optional<billing_api::TransactionType> plainType = rowTypeOf(*status, resolution);
  if (!paid && !plainType)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus,
                 "Failed to determine payment status. Received status: " + attributes.status().value_or("")));
  }

  if (!paid)
  {
    return appendDepositRow(billing, tx, psp, previous, invoice, rawBody, *plainType, std::nullopt, std::nullopt, conversionError);
  }

  // A paid invoice: whose money it is. TODO(account_service): today KYC is read from account_service's tables; here
  // through its API, inside the payment's transaction (the lock is held for the call).
  const boxpp::ServiceResult<BillingPlayerProfile> profile = billing.players().profile(previous.player_id());
  if (!profile.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*profile.error);
  }

  const boxpp::ServiceResult<PayplaceMatch> verdict = paidVerdict(billing, tx, service, invoice, *profile.value);
  if (!verdict.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*verdict.error);
  }

  return appendDepositRow(billing,
                          tx,
                          psp,
                          previous,
                          invoice,
                          rawBody,
                          heldAs(*verdict.value).value_or(billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider),
                          verdict.value->commentary(),
                          *profile.value,
                          conversionError);
}

} // namespace

std::optional<boxpp::ServiceError> recordDepositCallback(
  BillingService& billing, billing_api::PspId psp, billing_api::PayplaceService service, const PayplaceInvoice& invoice, const std::string& rawBody) noexcept
{
  // The payment is locked (BillingTx::latestRowLocked), so of two concurrent callbacks the second sees the first one's
  // row. TODO(billing): review — changed from today: today's lookup takes no lock (bug B7), so two could both credit.
  std::string conversionError;
  const boxpp::ServiceResult<PaymentTransactionData> written = billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      return recordDeposit(billing, tx, psp, service, invoice, rawBody, conversionError);
    });

  if (!written.ok())
  {
    return written.error;
  }

  if (written.value->type_id() == billing_api::TransactionType::DepositCurrencyConversionFailed)
  {
    return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, conversionError);
  }

  return std::nullopt;
}

} // namespace billing::psps::payplace
