#include "psps/payplace/PayplaceGateway.hpp"

#include "billing/ledger/LedgerRequests.hpp"
#include "generated/cpp/clients/PayplaceApiApiClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/PayplaceFiscalRequestTypeConversions.hpp"
#include "generated/cpp/enums/PayplaceFlowConversions.hpp"
#include "generated/cpp/enums/PayplacePaymentNetworkConversions.hpp"
#include "generated/cpp/enums/PayplaceServiceConversions.hpp"
#include "generated/cpp/enums/PayplaceTrxTypeConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/psps/PayplaceCardgateValidator.hpp"
#include "generated/cpp/models/psps/PayplaceCreatedPayoutValidator.hpp"
#include "generated/cpp/models/psps/PayplaceCustomerValidator.hpp"
#include "generated/cpp/models/psps/PayplaceFiscalFundsValidator.hpp"
#include "generated/cpp/models/psps/PayplaceFiscalReceiptValidator.hpp"
#include "generated/cpp/models/psps/PayplaceGatewayOptionsValidator.hpp"
#include "generated/cpp/models/psps/PayplaceInvoiceValidator.hpp"
#include "generated/cpp/models/psps/PayplaceMetadataValidator.hpp"
#include "generated/cpp/models/psps/PayplacePaymentInvoiceCreateAttributesValidator.hpp"
#include "generated/cpp/models/psps/PayplacePaymentInvoiceCreateDataValidator.hpp"
#include "generated/cpp/models/psps/PayplacePaymentInvoiceCreateValidator.hpp"
#include "generated/cpp/models/psps/PayplacePayoutInvoiceAttributesValidator.hpp"
#include "generated/cpp/models/psps/PayplacePayoutInvoiceCreateDataValidator.hpp"
#include "generated/cpp/models/psps/PayplacePayoutOptionsValidator.hpp"
#include "generated/cpp/types/Url.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Fees.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/payplace/PayplaceAmounts.hpp"
#include "psps/payplace/PayplaceCallbackFields.hpp"
#include "psps/payplace/PayplaceCardMasks.hpp"
#include "psps/payplace/PayplaceClients.hpp"
#include "psps/payplace/PayplaceFiscal.hpp"
#include "psps/payplace/PayplaceRows.hpp"
#include "psps/payplace/PayplaceVariants.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::psps::payplace
{

namespace
{

/// A boxpp::ServiceError with today's {"error": {"code", "description"}} text, as today's InternalErrorException carries it.
std::string getErrorJson(std::int32_t code, const std::string& description) noexcept
{
  nlohmann::json error = nlohmann::json::object();
  error["code"]        = code;        // safe: a new object
  error["description"] = description; // safe: a new object
  nlohmann::json body  = nlohmann::json::object();
  body["error"]        = error; // safe: a new object
  return body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string getJsonText(const nlohmann::json& document) noexcept
{
  return document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// Whether the provider settles in `currency` among the currencies of its hints rows
/// (ExchangeCalculator::getPspCurrencies, ExchangeCalculator.cpp:201-213).
bool hasCurrency(const std::vector<PspHintsData>& hints, billing_api::Currency currency) noexcept
{
  return std::any_of(hints.begin(),
                     hints.end(),
                     [currency](const PspHintsData& row)
                     {
                       return row.currency_id() == currency;
                     });
}

/// The fields of the next row, in a money config of its own (a conversion's currency).
NewPaymentTransactionData::Fields getRowIn(const PaymentTransactionData& previous,
                                           billing_api::TransactionType type,
                                           billing_api::MoneyType moneyType,
                                           billing_api::Currency currency,
                                           std::int64_t cents) noexcept
{
  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(previous, type);
  fields.money_type_id                     = moneyType;
  fields.currency_id                       = currency;
  fields.amount                            = getCentsOf(cents);
  fields.fee                               = getZeroOrMore(0);
  fields.country_tax                       = getZeroOrMore(0);
  return fields;
}

PspAnswer answerOf(const nlohmann::json& answer) noexcept
{
  return expectValid(PspAnswerValidator::create({.answer = getJsonText(answer)}), "PspAnswer");
}

} // namespace

PayplaceGateway::PayplaceGateway(BillingService& billing, billing_api::PspId psp) noexcept : billing_(billing), psp_(psp), payin_(), payout_()
{
  const std::optional<PayplaceSettings>& settings = billing.getSettings().psps().payplace();
  if (settings)
  {
    const PayplaceAccounts& accounts = getAccounts(*settings, psp);
    payin_                           = getClientFor(billing.clientTransport(), *settings, accounts.payin());
    payout_                          = getClientFor(billing.clientTransport(), *settings, accounts.payout());
  }
}

std::optional<boxpp::ServiceError> PayplaceGateway::recordDepositFailure(const DepositContext& context,
                                                                         const NewPaymentTransactionData::Fields& fields) noexcept
{
  const boxpp::ServiceResult<PaymentTransactionData> written = billing_.getStorage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      return appendRow(tx, billing_.getSettings(), fields, payments::LedgerEffect{});
    });

  if (!written.ok())
  {
    spdlog::error("[payplace] deposit {}: its failure row wasn't written: {}", std::string(context.transaction_uuid().value()), written.error->message());
    return written.error;
  }

  return std::nullopt;
}

boxpp::ServiceResult<DepositStarted> PayplaceGateway::requestDeposit(const DepositContext& context) noexcept
{
  // What today's provider throws (the core writes DepositLinkGenerationByPaymentProviderFailed and answers 500
  // DepositPreparationFailed) is internal(DepositPreparationFailed, …) with nothing written (PORTING_GUIDE).
  const std::optional<PayplaceSettings>& settings = billing_.getSettings().psps().payplace();
  if (!settings || !payin_)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "Payplace is not configured (psps.payplace)"));
  }

  const std::uint64_t playerId = context.profile().player_id().value();
  if (!context.profile().kyc())
  {
    // Today the deposit handler refuses before calling the provider, inside the same try (DepositAPI.cpp:450-484).
    return boxpp::ServiceResult<DepositStarted>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "missing KYC personal data for playerId: " + std::to_string(playerId)));
  }

  const KycPersonalData& kyc = *context.profile().kyc();
  const std::string fullName = kyc.full_name().value_or("");
  const std::string taxId    = kyc.document_id().value_or("");
  if (fullName.empty())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "No full name ('full_name') provided"));
  }

  if (taxId.empty())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "No tax id ('document_id') provided"));
  }

  const boxpp::ServiceResult<PaymentTransactionData> requested = billing_.getStorage().read<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> rowById = tx.getRowById(context.requested_row_id());
      if (!rowById.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(rowById));
      }

      if (!*rowById.value)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          internal(billing_api::DepositErrorCode::DepositPreparationFailed, "the deposit's request row is missing"));
      }

      return boxpp::ServiceResult<PaymentTransactionData>::of(**rowById.value);
    });

  if (!requested.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*requested.error);
  }

  const boxpp::ServiceResult<PspData> pspRow = billing_.getStorage().read<PspData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PspData>
    {
      const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = tx.getHintsOf(psp_);
      if (!hintsOf.ok())
      {
        return boxpp::ServiceResult<PspData>::ofError(boxpp::errorOf(hintsOf));
      }

      if (hintsOf.value->empty())
      {
        return boxpp::ServiceResult<PspData>::ofError(
          internal(billing_api::DepositErrorCode::DepositPreparationFailed, "failed to determine payment provider currencies"));
      }

      const boxpp::StorageResult<std::optional<PspData>> psp = tx.getPsp(psp_);
      if (!psp.ok())
      {
        return boxpp::ServiceResult<PspData>::ofError(boxpp::errorOf(psp));
      }

      if (!*psp.value || !hasCurrency(*hintsOf.value, (*psp.value)->currency_id()))
      {
        return boxpp::ServiceResult<PspData>::ofError(
          internal(billing_api::DepositErrorCode::DepositPreparationFailed, "no payment provider currency match for player's deposit currency"));
      }

      return boxpp::ServiceResult<PspData>::of(**psp.value);
    });

  if (!pspRow.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*pspRow.error);
  }

  const Funds& funds                          = context.request().funds();
  const std::int64_t requestedCents           = funds.amount().value();
  const billing_api::Currency depositCurrency = pspRow.value->currency_id();
  const std::string kycJson                   = kyc.raw();

  // A failed conversion writes DepositCurrencyConversionFailed and throws today, so the core writes its
  // DepositLinkGenerationByPaymentProviderFailed after it (PayplacePp.cpp:208-281, DepositAPI.cpp:512-537).
  // TODO(billing): today's row keeps the KYC data the provider got as its request (name, tax id); kept.
  const auto conversionFailed = [&](billing_api::MoneyType moneyType, billing_api::Currency currency, std::int64_t cents, const std::string& text)
  {
    NewPaymentTransactionData::Fields fields =
      getRowIn(*requested.value, billing_api::TransactionType::DepositCurrencyConversionFailed, moneyType, currency, cents);

    fields.request_to_psp = payments::getPayload(kycJson);
    fields.psp_response   = payments::getPayload(text);
    if (const std::optional<boxpp::ServiceError> notWritten = recordDepositFailure(context, fields))
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*notWritten);
    }

    const std::int32_t code = static_cast<std::int32_t>(billing_api::DepositErrorCode::DepositCurrencyConversionFailed);
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositPreparationFailed, getErrorJson(code, text)));
  };

  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp = billing_.getExchange().getFromBaseToPsp(requestedCents, funds.currency_id(), depositCurrency);
  if (!fromBaseToPsp.ok())
  {
    return conversionFailed(funds.money_type_id(), funds.currency_id(), requestedCents, "to payment currency funds: " + fromBaseToPsp.error->message());
  }

  const std::int64_t feeCents                        = money::getPspFee(*pspRow.value, *fromBaseToPsp.value, true, true);
  const std::int64_t totalCents                      = *fromBaseToPsp.value + feeCents;
  const boxpp::ServiceResult<std::int64_t> baseCents = billing_.getExchange().toBase(requestedCents, funds.currency_id());
  if (!baseCents.ok())
  {
    return conversionFailed(funds.money_type_id(), funds.currency_id(), requestedCents, "to base currency funds: " + baseCents.error->message());
  }

  const boxpp::ServiceResult<std::int64_t> baseFeeCents = billing_.getExchange().toBase(feeCents, depositCurrency);
  if (!baseFeeCents.ok())
  {
    return conversionFailed(funds.money_type_id(), depositCurrency, feeCents, "to base currency fee funds: " + baseFeeCents.error->message());
  }

  // The invoice (createDepositTransaction, PayplacePp.cpp:1464-1498).
  const billing_api::PayplaceService payinService = getPayinService(psp_, context.request().platform());
  const bool isCard                               = psp_ == billing_api::PspId::PayplaceCard;
  const std::string uuidText                      = std::string(context.transaction_uuid().value());

  const boxpp::CreateResult<PayplaceCustomer> customer = PayplaceCustomerValidator::create({
    .reference_id      = std::to_string(playerId),
    .name              = fullName,
    .individual_tax_id = taxId,
  });

  const boxpp::CreateResult<PayplaceMetadata> metadata = PayplaceMetadataValidator::create({
    .purpose = settings->payin_purpose(),
    .tax     = std::nullopt,
  });

  const std::optional<PayplaceGatewayOptions> gatewayOptions =
    isCard
      ? std::optional<PayplaceGatewayOptions>{expectValid(PayplaceGatewayOptionsValidator::create({
                                                            .cardgate = expectValid(PayplaceCardgateValidator::create({.tokenize = true}), "PayplaceCardgate"),
                                                          }),
                                                          "PayplaceGatewayOptions")}
      : std::nullopt;

  if (!customer.model || !metadata.model)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed,
               "the Payplace invoice breaks its model: " + customer.error.value_or(metadata.error.value_or(""))));
  }

  const boxpp::CreateResult<PayplacePaymentInvoiceCreateAttributes> attributes = PayplacePaymentInvoiceCreateAttributesValidator::create({
    .amount          = getAmountText(totalCents),
    .return_url      = std::string(settings->result_url().value()) + uuidText,
    .callback_url    = std::string(settings->deposit_webhook_url().value()),
    .currency        = billing_api::toStringStd(depositCurrency),
    .service         = billing_api::toStringStd(payinService),
    .reference_id    = uuidText,
    .gateway_options = gatewayOptions,
    // NOTE (today): only the card invoice holds the money first (pre-auth), captured or voided by chron/payplace_preauth.
    .flow = isCard ? std::optional<std::string>{billing_api::toStringStd(billing_api::PayplaceFlow::DelayedCharge)} : std::nullopt,
    // NOTE (today): IBAN invoices don't work in test mode, so they are always live (PayplacePp.cpp:1489-1491).
    .test_mode = payinService == billing_api::PayplaceService::MtbUahInvoice ? false : settings->test_mode(),
    .customer  = *customer.model,
    .metadata  = *metadata.model,
  });

  if (!attributes.model)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "the Payplace invoice breaks its model: " + attributes.error.value_or("")));
  }

  const PayplacePaymentInvoiceCreate invoice =
    expectValid(PayplacePaymentInvoiceCreateValidator::create({
                  .data = expectValid(PayplacePaymentInvoiceCreateDataValidator::create({
                                        .type       = billing_api::toStringStd(billing_api::PayplaceTrxType::PaymentInvoices),
                                        .attributes = *attributes.model,
                                      }),
                                      "PayplacePaymentInvoiceCreateData"),
                }),
                "PayplacePaymentInvoiceCreate");

  const std::string invoiceJson = getJson<PayplacePaymentInvoiceCreate, PayplacePaymentInvoiceCreateValidator>(invoice);

  // A refused or unreadable invoice: today's depositCreationFail (PayplacePp.cpp:283-316), its own row, then a
  // 500 without a row of the core's (today's provider returns the error rather than throwing).
  const auto creationFailed = [&](const std::string& response, const std::string& text)
  {
    NewPaymentTransactionData::Fields rowIn = getRowIn(*requested.value,
                                                       billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
                                                       funds.money_type_id(),
                                                       funds.currency_id(),
                                                       *baseCents.value);

    rowIn.fee            = getZeroOrMore(*baseFeeCents.value);
    rowIn.request_to_psp = payments::getPayload(invoiceJson);
    rowIn.psp_response   = payments::getPayload(response);
    if (const std::optional<boxpp::ServiceError> notWritten = recordDepositFailure(context, rowIn))
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*notWritten);
    }

    // TODO(billing): no DepositErrorCode here: internal(DepositPreparationFailed, …) would make the core write its
    // own failure row after this one (docs/requests/payplace.md). Today's answer is the same 500.
    return boxpp::ServiceResult<DepositStarted>::ofError(internal("failed to create Payplace deposit transaction: " + text));
  };

  const boxpp::ClientResult<PayplaceInvoice> answered = payin_->createPaymentInvoice(invoice.fields());
  if (!answered.ok() || !answered.data)
  {
    const std::string text = answered.error.value_or("no answer");
    return creationFailed(text, text);
  }

  const std::string answerJson = getJson<PayplaceInvoice, PayplaceInvoiceValidator>(*answered.data);
  if (!answered.data->data().attributes())
  {
    return creationFailed(answerJson, "invalid deposit response structure");
  }

  const std::optional<std::string>& hppUrl = answered.data->data().attributes()->hpp_url();
  if (!hppUrl)
  {
    return creationFailed(answerJson, "no redirect url retrieved");
  }

  // The card invoice waits for its hold (DepositWebhookAuthPending, PayplacePp.cpp:352-356).
  const billing_api::TransactionType type =
    isCard ? billing_api::TransactionType::DepositWebhookAuthPending : billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider;

  NewPaymentTransactionData::Fields rowIn = getRowIn(*requested.value, type, funds.money_type_id(), funds.currency_id(), *baseCents.value);
  rowIn.fee                               = getZeroOrMore(*baseFeeCents.value);
  rowIn.psp_transaction_id                = getInvoiceId(answered.data->data().id());
  rowIn.request_to_psp                    = payments::getPayload(invoiceJson);
  // TODO(billing): today the provider's whole answer is stored; the client gives its model, so what billing reads
  // of it is (TODO(boxpp): a client's raw answer body).
  rowIn.psp_response = payments::getPayload(answerJson);

  const boxpp::ServiceResult<PaymentTransactionData> written = billing_.getStorage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      return appendRow(tx, billing_.getSettings(), rowIn, payments::LedgerEffect{});
    });

  if (!written.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*written.error);
  }

  // TODO(billing): today any hpp_url text is sent to the player; one that isn't an http(s) URL is dropped here.
  const std::optional<billing_api::Url> url = billing_api::Url::create(*hppUrl).value;
  if (!url)
  {
    spdlog::warn("[payplace] deposit {}: hpp_url is not a URL", uuidText);
  }

  return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                .transaction_uuid = context.transaction_uuid(),
                                                                .url              = url,
                                                                .transaction_id   = std::nullopt,
                                                              }),
                                                              "DepositStarted"));
}

boxpp::ServiceResult<PspAnswer> PayplaceGateway::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  // TODO(billing): review — changed from today: today a failure inside the payout writes its own row
  // (WithdrawalConversionToPaymentProviderCurrencyFailed or WithdrawalRequestDeclinedByPaymentProvider) and a
  // refund, and the card variant commits them on its own connection whatever the approval does (bug B10).
  // Here every failure rolls the whole approval back (the contract): no row, no refund, the withdrawal stays
  // approvable. Today: PayplacePp.cpp:1280-1421, PayplaceCardPp.cpp:37-40.
  const std::optional<PayplaceSettings>& settings = billing_.getSettings().psps().payplace();
  if (!settings || !payout_)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "Payplace is not configured (psps.payplace)"));
  }

  const std::uint64_t playerId = context.profile().player_id().value();
  if (!context.profile().kyc())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "missing KYC personal data for playerId: " + std::to_string(playerId)));
  }

  // The payee is KYC's, whatever the request said (WithdrawalAPI.cpp:1484-1488,1536-1540).
  const std::string cardHolderName = context.profile().kyc()->full_name().value_or("");
  const std::string documentId     = context.profile().kyc()->document_id().value_or("");
  const bool isCard                = psp_ == billing_api::PspId::PayplaceCard;
  const std::string cardNumber     = context.request().card_number().value_or("");

  if (isCard)
  {
    // matchWithdrawalAndDepositCard (BasePp.cpp:113-127). TODO(billing): today's query doesn't skip archived KYC
    // cards (bug B30); BillingTx::getKycCards reads what it reads; kept.
    const boxpp::StorageResult<std::vector<KycCardData>> kycCards = tx.getKycCards(context.profile().player_id());
    if (!kycCards.ok())
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(kycCards));
    }

    const bool matches = std::any_of(kycCards.value->begin(),
                                     kycCards.value->end(),
                                     [&cardNumber](const KycCardData& card)
                                     {
                                       return card.card_mask() && cardMaskMatchesCardNumber(card.card_mask()->value(), cardNumber);
                                     });

    if (!matches)
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(
        badRequest(billing_api::WithdrawalErrorCode::WithdrawalCardNotMatchingDeposit, "withdrawal must be done with the same deposit card"));
    }
  }

  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = tx.getHintsOf(psp_);
  if (!hintsOf.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(hintsOf));
  }

  if (hintsOf.value->empty())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::DepositErrorCode::FundsInvalidCurrency, "failed to determine payment provider currencies"));
  }

  const boxpp::StorageResult<std::optional<PspData>> pspRow = tx.getPsp(psp_);
  if (!pspRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(pspRow));
  }

  if (!*pspRow.value || !hasCurrency(*hintsOf.value, (*pspRow.value)->currency_id()))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::DepositErrorCode::FundsInvalidCurrency, "no payment provider currency match for player's withdraw currency"));
  }

  const PspData& psp                             = **pspRow.value;
  const billing_api::Currency withdrawalCurrency = psp.currency_id();
  const PaymentTransactionData& original         = context.original_row();
  const std::int64_t grossCents                  = original.amount().value();

  const auto conversionFailed = [](const std::string& text)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::WithdrawalErrorCode::WithdrawalCurrencyConversionFailed, text));
  };

  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp = billing_.getExchange().getFromBaseToPsp(grossCents, original.currency_id(), withdrawalCurrency);
  if (!fromBaseToPsp.ok())
  {
    return conversionFailed("to payment currency funds: " + fromBaseToPsp.error->message());
  }

  const std::int64_t feeCents                           = money::getPspFee(psp, grossCents, false, true);
  const boxpp::ServiceResult<std::int64_t> convertedFee = billing_.getExchange().getFromBaseToPsp(feeCents, original.currency_id(), withdrawalCurrency);
  if (!convertedFee.ok())
  {
    return conversionFailed("to payment currency funds: " + convertedFee.error->message());
  }

  if (!context.profile().traffic_country_id())
  {
    // TODO(billing): a missing traffic country is reported as a failed conversion (bug B25); kept. Today: PayplacePp.cpp:1372-1378.
    return conversionFailed("failed to get traffic country id for the player id " + std::to_string(playerId));
  }

  const boxpp::StorageResult<std::vector<CountryTaxData>> countryTaxes = tx.getCountryTaxes(psp_, *context.profile().traffic_country_id());
  if (!countryTaxes.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(countryTaxes));
  }

  // Ukraine's 18% income tax and 5% military levy, each rounded up on the gross (BasePp.cpp:83-105, payplace.md N7).
  const std::int64_t taxCents                           = money::getCountryTax(*countryTaxes.value, grossCents, true);
  const boxpp::ServiceResult<std::int64_t> convertedTax = billing_.getExchange().getFromBaseToPsp(taxCents, original.currency_id(), withdrawalCurrency);
  if (!convertedTax.ok())
  {
    return conversionFailed("to payment currency funds: " + convertedTax.error->message());
  }

  // Each part converted on its own, the payout net of both (PayplacePp.cpp:1389-1392).
  const std::int64_t netCents = *fromBaseToPsp.value - *convertedFee.value - *convertedTax.value;

  // The payout (createWithdrawalTransaction, PayplacePp.cpp:1538-1577).
  const boxpp::CreateResult<PayplaceCustomer> customer = PayplaceCustomerValidator::create({
    .reference_id      = std::to_string(playerId),
    .name              = cardHolderName,
    .individual_tax_id = documentId,
  });

  const boxpp::CreateResult<PayplaceMetadata> metadata = PayplaceMetadataValidator::create({
    .purpose = settings->payout_purpose(),
    .tax     = isCard ? std::nullopt : std::optional<std::string>{"0"},
  });

  if (!customer.model || !metadata.model)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed,
                                                             "the Payplace payout breaks its model: " + customer.error.value_or(metadata.error.value_or(""))));
  }

  const std::optional<PayplacePayoutOptions> options = isCard ? std::nullopt
                                                              : std::optional<PayplacePayoutOptions>{expectValid(PayplacePayoutOptionsValidator::create({
                                                                                                                   .allow_partially = false,
                                                                                                                   .auto_process    = true,
                                                                                                                 }),
                                                                                                                 "PayplacePayoutOptions")};

  const boxpp::CreateResult<PayplacePayoutInvoiceAttributes> attributes = PayplacePayoutInvoiceAttributesValidator::create({
    .service      = billing_api::toStringStd(getPayoutService(psp_)),
    .amount       = getAmountText(netCents),
    .callback_url = std::string(settings->withdrawal_webhook_url().value()),
    .currency     = billing_api::toStringStd(withdrawalCurrency),
    .reference_id = std::string(original.uuid().value()),
    // NOTE (today): unlike an IBAN invoice, an IBAN payout follows the environment (payplace.md N8).
    .test_mode   = settings->test_mode(),
    .customer    = *customer.model,
    .metadata    = *metadata.model,
    .description = isCard ? std::nullopt : std::optional<std::string>{settings->payout_purpose()},
    .options     = options,
  });

  if (!attributes.model)
  {
    // A negative net amount (fee and tax above the gross) breaks the amount's pattern; today it went out as "-1.00".
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "the Payplace payout breaks its model: " + attributes.error.value_or("")));
  }

  // TODO(boxpp): a field named `fields`: the attributes go as JSON with `fields` added here.
  nlohmann::json attributesJson =
    nlohmann::json::parse(getJson<PayplacePayoutInvoiceAttributes, PayplacePayoutInvoiceAttributesValidator>(*attributes.model), nullptr, false);

  if (!attributesJson.is_object())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("the Payplace payout's attributes aren't a JSON object"));
  }

  nlohmann::json payee = nlohmann::json::object();
  if (isCard)
  {
    payee["card_number"] = cardNumber; // safe: a new object
  }
  else
  {
    payee["iban"] = context.request().iban() ? std::string(context.request().iban()->value()) : std::string(); // safe: a new object
  }

  attributesJson["fields"] = payee; // safe: checked to be an object above

  const boxpp::ClientResult<PayplaceCreatedPayout> answered = payout_->createPayoutInvoice({
    .data = expectValid(PayplacePayoutInvoiceCreateDataValidator::create({
                          .type       = billing_api::toStringStd(billing_api::PayplaceTrxType::PayoutInvoices),
                          .attributes = getJsonText(attributesJson),
                        }),
                        "PayplacePayoutInvoiceCreateData"),
  });

  // TODO(billing): review — changed from today: today a failed payout call writes WithdrawalRequestDeclinedByPaymentProvider
  // and a refund, then returns the JSON array ["error", "…"] (bug B11), which finalizeWithdrawalApproval doesn't see as
  // an error: the approval commits and answers 200 as if paid. Here a failed payout answers BadGateway (502) and the
  // approval rolls back. Today: PayplacePp.cpp:1403-1413, WithdrawalAPI.cpp:1495,1547.
  if (!answered.ok() || !answered.data)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(badGateway("failed to create Payplace withdrawal transaction: " + answered.error.value_or("no answer")));
  }

  if (!answered.data->data().attributes())
  {
    // TODO(billing): Payplace answered 201, so the payout may exist, yet the approval fails, as today (PayplacePp.cpp:1398-1401).
    return boxpp::ServiceResult<PspAnswer>::ofError(badGateway("failed to create Payplace withdrawal transaction: invalid withdrawal response structure"));
  }

  // The payout's row in the provider's currency (PayplacePp.cpp:1423-1446): no balance change.
  // TODO(billing): review — changed from today: today the request is stored as sent, the card's full number included
  // (bug B20); here the stored copy has it masked.
  nlohmann::json storedAttributes = attributesJson;
  if (isCard)
  {
    nlohmann::json storedPayee = nlohmann::json::object();
    storedPayee["card_number"] = getMaskedCardNumber(cardNumber); // safe: a new object
    storedAttributes["fields"] = storedPayee;                     // safe: a copy of the object above
  }

  nlohmann::json storedData    = nlohmann::json::object();
  storedData["type"]           = billing_api::toStringStd(billing_api::PayplaceTrxType::PayoutInvoices); // safe: a new object
  storedData["attributes"]     = storedAttributes;                                                       // safe: a new object
  nlohmann::json storedRequest = nlohmann::json::object();
  storedRequest["data"]        = storedData; // safe: a new object

  NewPaymentTransactionData::Fields fields =
    payments::getNextRowFields(context.approval_row(), billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider);

  fields.money_type_id            = original.money_type_id();
  fields.currency_id              = withdrawalCurrency;
  fields.amount                   = getCentsOf(*fromBaseToPsp.value);
  fields.fee                      = getZeroOrMore(*convertedFee.value);
  fields.country_tax              = getZeroOrMore(*convertedTax.value);
  fields.psp_id                   = psp_;
  fields.player_payment_method_id = original.player_payment_method_id();
  fields.psp_transaction_id       = getInvoiceId(answered.data->data().id());
  fields.request_to_psp           = payments::getPayload(getJsonText(storedRequest));
  fields.psp_response             = payments::getPayload(getJson<PayplaceCreatedPayout, PayplaceCreatedPayoutValidator>(*answered.data));
  const boxpp::ServiceResult<PaymentTransactionData> written = appendRow(tx, billing_.getSettings(), fields, payments::LedgerEffect{});
  if (!written.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*written.error);
  }

  nlohmann::json answer     = nlohmann::json::object();
  answer["withdrawal_info"] = "withdrawal requested succesfully"; // safe: a new object (today's spelling)
  return boxpp::ServiceResult<PspAnswer>::of(answerOf(answer));
}

boxpp::ServiceResult<PspAnswer> PayplaceGateway::approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept
{
  const std::string uuidText                                                        = std::string(transactionUuid.value());
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(transactionUuid);
  if (!latestRowLocked.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuidText));
  }

  const PaymentTransactionData& held = **latestRowLocked.value;
  // TODO(billing): a card hold the pre-auth job voided is row 57 too, and is credited here though its money went back
  // to the card (bug B9). The payment's lock serialises this with the job and the webhooks, but doesn't fix it: the
  // void comes first, then the row, then a PRM; kept. Today: PayplaceCardPp.cpp:184-205, PayplacePp.cpp:79-87.
  if (held.type_id() != billing_api::TransactionType::DepositRefundedByPrmPersonMismatch &&
      held.type_id() != billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard &&
      held.type_id() != billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      badRequest(billing_api::DepositErrorCode::IncorrectPreviousTransactionTypeId,
                 "inappropriate previous transaction type state id: " + std::to_string(billing_api::toInt(held.type_id()))));
  }

  std::optional<std::string> rrn;
  std::optional<std::string> approvalCode;
  if (psp_ == billing_api::PspId::PayplaceCard)
  {
    if (!held.psp_response() || held.psp_response()->value().empty())
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(badRequest(billing_api::DepositErrorCode::DepositNoRrn, "No stored payment provider response"));
    }

    const nlohmann::json stored = nlohmann::json::parse(held.psp_response()->value(), nullptr, false);
    if (stored.is_discarded() || !stored.is_object())
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(badRequest(billing_api::DepositErrorCode::DepositNoRrn, "Invalid stored payment provider response"));
    }

    const std::optional<nlohmann::json> storedAttribute = getStoredAttribute(stored, "rrn");
    if (!storedAttribute)
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(badRequest(billing_api::DepositErrorCode::DepositNoRrn, "Stored response does not contain rrn"));
    }

    const std::optional<nlohmann::json> storedCode = getStoredAttribute(stored, "approval_code");
    if (!storedCode)
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(
        badRequest(billing_api::DepositErrorCode::DepositNoApprovalCode, "Stored response does not contain approval code"));
    }

    // TODO(billing): review — changed from today: a non-string rrn or approval code threw (500); here it is empty.
    rrn          = storedAttribute->is_string() ? storedAttribute->get<std::string>() : std::string();
    approvalCode = storedCode->is_string() ? storedCode->get<std::string>() : std::string();
  }

  // TODO(account_service): today the receipt's e-mail is read from account_service's tables (PayplacePp.cpp:94-111).
  const boxpp::ServiceResult<BillingPlayerProfile> profile = billing_.getPlayers().getProfile(held.player_id());
  if (!profile.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*profile.error);
  }

  // The credit (PayplacePp.cpp:142-166): the held row's funds and fee, the manager's comment.
  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(held, billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider);
  fields.commentary                        = getComment(comment);

  const boxpp::ServiceResult<PaymentTransactionData> written = appendRow(tx,
                                                                         billing_.getSettings(),
                                                                         fields,
                                                                         [](const PaymentTransactionData& row)
                                                                         {
                                                                           return ledger::depositApproved(row, row.amount().value());
                                                                         });

  if (!written.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*written.error);
  }

  // The core notifies the player (DepositApproveByPp, bonuses) and, but for IBAN, asks for the fiscal receipt from
  // `fiscal_request`, after this (DepositAPI.cpp:1974-1996): the answer is today's {transaction_type, player_id,
  // transaction_uuid, delta, fiscal_request} (PayplacePp.cpp:168-173).
  const PayplaceFiscalReceipt receipt =
    expectValid(PayplaceFiscalReceiptValidator::create({
                  .type             = static_cast<std::int32_t>(billing_api::toInt(billing_api::PayplaceFiscalRequestType::Deposit)),
                  .transaction_uuid = transactionUuid,
                  .psp              = static_cast<std::int32_t>(billing_api::toInt(psp_)),
                  .funds            = getFiscalFunds(held.money_type_id(), held.currency_id(), held.amount().value()),
                  .email            = profile.value->email() ? std::optional<std::string>{std::string(profile.value->email()->value())} : std::nullopt,
                  .card_number      = std::nullopt,
                  .payment_network  = static_cast<std::int32_t>(billing_api::toInt(billing_api::PayplacePaymentNetwork::Unknown)),
                  .rrn              = rrn,
                  .approval_code    = approvalCode,
                  .payouts          = std::nullopt,
                }),
                "PayplaceFiscalReceipt");

  const nlohmann::json fiscalRequest = nlohmann::json::parse(getJson<PayplaceFiscalReceipt, PayplaceFiscalReceiptValidator>(receipt), nullptr, false);

  const nlohmann::json delta = nlohmann::json::parse(
    getJson<PayplaceFiscalFunds, PayplaceFiscalFundsValidator>(getFiscalFunds(held.money_type_id(), held.currency_id(), held.amount().value())),
    nullptr,
    false);

  nlohmann::json answer      = nlohmann::json::object();
  answer["transaction_type"] = billing_api::toStringStd(billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider); // safe: a new object
  answer["player_id"]        = held.player_id().value();                                                                        // safe: a new object
  answer["transaction_uuid"] = uuidText;                                                                                        // safe: a new object
  answer["delta"]            = delta;                                                                                           // safe: a new object
  answer["fiscal_request"]   = fiscalRequest;                                                                                   // safe: a new object
  return boxpp::ServiceResult<PspAnswer>::of(answerOf(answer));
}

} // namespace billing::psps::payplace
