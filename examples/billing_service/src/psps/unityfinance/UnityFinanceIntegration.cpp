#include "psps/unityfinance/UnityFinanceIntegration.hpp"

#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/UnityFinancePaymentMethodConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/Funds.hpp"
#include "generated/cpp/models/psps/UnityFinanceProcessRequestValidator.hpp"
#include "generated/cpp/models/psps/UnityFinanceRedirectValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "generated/cpp/types/Url.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Amounts.hpp"
#include "logic/money/Fees.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/interkassa/DecodedBodyForm.hpp"
#include "psps/unityfinance/UnityFinanceProcessCall.hpp"
#include "psps/unityfinance/UnityFinanceSignature.hpp"
#include "psps/unityfinance/UnityFinanceStatuses.hpp"
#include "psps/unityfinance/UnityFinanceWebhooks.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/client/HttpTransport.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::psps::unityfinance
{

namespace
{

// The invoice currency: always EUR (UnityFinancePp.cpp:102), not the provider row's currency. The hints must
// list it all the same.
constexpr billing_api::Currency depositCurrency = billing_api::Currency::EUR;

boxpp::ServiceError preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

std::string dumped(const nlohmann::json& json) noexcept
{
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// The process call's form fields, in the names UnityFinance reads. TODO(boxpp): form:: encoding.
std::map<std::string, std::string> getForm(const UnityFinanceProcessRequest& request) noexcept
{
  std::map<std::string, std::string> form{
    {"ik_act", std::string(UnityFinanceProcessRequest::ikAct())},
    {"ik_am", request.ikAm()},
    {"ik_co_id", request.ikCoId()},
    {"ik_cur", request.ikCur()},
    {"ik_customer_email", std::string(request.ikCustomerEmail().value())},
    {"ik_desc", request.ikDesc()},
    {"ik_ia_u", std::string(request.ikIaU().value())},
    {"ik_payment_currency", request.ikPaymentCurrency()},
    {"ik_payment_method", request.ikPaymentMethod()},
    {"ik_pm_no", std::string(request.ikPmNo().value())},
    {"ik_result_url", std::string(request.ikResultUrl().value())},
  };

  if (request.ikSign())
  {
    form.insert_or_assign("ik_sign", *request.ikSign());
  }

  return form;
}

/// Whether the provider's hints list `currency` (today's getPspCurrencies check,
/// UnityFinancePp.cpp:95-106). TODO(billing): review — changed from today: today's exceptions here carried
/// a null JSON that made their constructor throw (as Interkassa's bug B6), so the text the core stored was
/// nlohmann's; here it is the text today's code meant.
std::optional<boxpp::ServiceError> checkCurrencies(BillingService& billing) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = billing.getStorage().getHintsOf(billing_api::PspId::UnityFinance);
  if (!hintsOf.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(hintsOf));
  }

  if (hintsOf.value->empty())
  {
    return preparationFailed("failed to determine payment provider currencies");
  }

  const bool listed = std::any_of(hintsOf.value->begin(),
                                  hintsOf.value->end(),
                                  [](const PspHintsData& row)
                                  {
                                    return row.currencyId() == depositCurrency;
                                  });

  if (!listed)
  {
    return preparationFailed("no payment provider currency match for player's deposit currency");
  }

  return std::nullopt;
}

/// The provider's deposit fee on `cents` of EUR (BasePp::calculateFee: gross-up at deposit_fee_ratio, rounded
/// up, plus the flat fee). TODO(billing): the flat fee is in the provider's currency, added unconverted
/// (nuance 4); right only while the provider row's currency is EUR.
boxpp::ServiceResult<std::int64_t> getFee(BillingService& billing, std::int64_t cents) noexcept
{
  const boxpp::StorageResult<std::optional<PspData>> psp = billing.getStorage().getPsp(billing_api::PspId::UnityFinance);
  if (!psp.ok())
  {
    return boxpp::ServiceResult<std::int64_t>::ofError(boxpp::errorOf(psp));
  }

  if (!psp.value->has_value())
  {
    return boxpp::ServiceResult<std::int64_t>::ofError(preparationFailed("no psp row for UnityFinance"));
  }

  return boxpp::ServiceResult<std::int64_t>::of(money::getPspFee(**psp.value, cents, true, true));
}

/// Appends one row of the deposit in its own transaction.
boxpp::ServiceResult<PaymentTransactionData> recordRow(BillingService& billing, const NewPaymentTransactionData::Fields& fields) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  return billing.getStorage().write<PaymentTransactionData>(
    [&billing, &row](BillingTx& tx)
    {
      return payments::record(tx, billing.getSettings(), *row.value);
    });
}

/// Today's depositCurrencyConversionFail (UnityFinancePp.cpp:60-93): a DepositCurrencyConversionFailed row
/// for `cents` of `currency` (no balance effect), the request as the player sent it and the error text; the
/// answer is Internal DepositCurrencyConversionFailed (today's 500).
boxpp::ServiceError conversionFailed(
  BillingService& billing, const DepositContext& context, billing_api::Currency currency, std::int64_t cents, const std::string& errorText) noexcept
{
  const std::optional<billing_api::Cents> amount     = payments::getCents(cents);
  const std::optional<billing_api::CentsOrZero> zero = payments::getCentsOrZero(0);
  if (!amount || !zero)
  {
    return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText);
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded =
    recordRow(billing,
              NewPaymentTransactionData::Fields{
                .uuid                  = context.transactionUuid(),
                .playerId              = context.profile().playerId(),
                .typeId                = billing_api::TransactionType::DepositCurrencyConversionFailed,
                .moneyTypeId           = context.request().funds().moneyTypeId(),
                .currencyId            = currency,
                .amount                = *amount,
                .fee                   = *zero,
                .countryTax            = *zero,
                .resolutionId          = std::nullopt,
                .pspId                 = billing_api::PspId::UnityFinance,
                .playerPaymentMethodId = std::nullopt,
                .pspTransactionId      = std::nullopt,
                .requestToPsp          = payments::getPayload(getJson<DepositRequest, DepositRequestValidator>(context.request())),
                .pspResponse           = payments::getPayload(errorText),
                .commentary            = std::nullopt,
              });

  if (!recorded.ok())
  {
    return *recorded.error;
  }

  return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText);
}

/// The invoice: every field but the signature (UnityFinancePp.cpp:138-149).
boxpp::CreateResult<UnityFinanceProcessRequest>
getInvoice(const UnityFinanceSettings& settings, const DepositContext& context, const billing_api::EmailAddress& email, std::int64_t totalCents) noexcept
{
  const std::string uuid                          = std::string(context.transactionUuid().value());
  const std::optional<billing_api::Url> resultUrl = billing_api::Url::create(std::string(settings.resultUrl().value()) + uuid).value;
  if (!resultUrl)
  {
    return boxpp::CreateResult<UnityFinanceProcessRequest>{
      .model = nullptr,
      .error = "the result URL with the uuid is not a URL",
    };
  }

  return UnityFinanceProcessRequestValidator::create({
    .ikAm              = money::getDecimalText(totalCents),
    .ikCoId            = settings.checkoutId(),
    .ikCur             = billing_api::toStringStd(depositCurrency),
    .ikCustomerEmail   = email,
    .ikDesc            = settings.depositDescription(),
    .ikIaU             = settings.depositWebhookUrl(),
    .ikPaymentCurrency = billing_api::toStringStd(depositCurrency),
    .ikPaymentMethod   = billing_api::toStringStd(getPaymentMethodOf(context.request().platform())),
    .ikPmNo            = context.transactionUuid(),
    .ikResultUrl       = *resultUrl,
    .ikSign            = std::nullopt,
  });
}

} // namespace

UnityFinanceIntegration::UnityFinanceIntegration(BillingService& billing) noexcept : billing_(billing)
{
}

billing_api::PspId UnityFinanceIntegration::getPsp() const noexcept
{
  return billing_api::PspId::UnityFinance;
}

boxpp::ServiceResult<DepositStarted> UnityFinanceIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<UnityFinanceSettings>& configured = billing_.getSettings().psps().unityFinance();
  if (!configured)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("UnityFinance is not configured"));
  }

  const UnityFinanceSettings& settings = *configured;
  if (const std::optional<boxpp::ServiceError> refused = checkCurrencies(billing_))
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*refused);
  }

  const std::optional<billing_api::EmailAddress>& email = context.profile().email();
  if (!email)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      preparationFailed("failed to generate deposit link since no email found for playerId " + context.profile().playerId().toString()));
  }

  const Funds& requested = context.request().funds();

  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp =
    billing_.getExchange().getFromBaseToPsp(requested.amount().value(), requested.currencyId(), depositCurrency);

  if (!fromBaseToPsp.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      conversionFailed(billing_, context, requested.currencyId(), requested.amount().value(), "to payment currency funds: " + fromBaseToPsp.error->message()));
  }

  const boxpp::ServiceResult<std::int64_t> fee = getFee(billing_, *fromBaseToPsp.value);
  if (!fee.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*fee.error);
  }

  const boxpp::CreateResult<UnityFinanceProcessRequest> invoice = getInvoice(settings, context, *email, *fromBaseToPsp.value + *fee.value);
  if (!invoice.model)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("UnityFinance invoice: " + invoice.error.value_or("")));
  }

  std::map<std::string, std::string> form                = getForm(*invoice.model);
  const std::optional<std::string> unityFinanceSignature = getUnityFinanceSignature(form, settings.signatureKey());
  if (!unityFinanceSignature)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("UnityFinance signature: OpenSSL failed"));
  }

  form.insert_or_assign("ik_sign", *unityFinanceSignature);

  // Test builds only (today's __ALLOW_BOTS__): no call, a dummy URL (UnityFinancePp.cpp:152-160).
  const bool isTest = billing_.getSettings().allowTestMode() && context.request().isTest().value_or(false);

  const boxpp::ServiceResult<UnityFinanceRedirect> redirect =
    isTest ? boxpp::ServiceResult<UnityFinanceRedirect>::of(expectValid(UnityFinanceRedirectValidator::create({
                                                                          .location = "DummyRedirectUrl",
                                                                          .answer   = "null",
                                                                        }),
                                                                        "UnityFinanceRedirect"))
           : requestRedirectUrl(billing_.clientTransport(), settings, form);

  if (!redirect.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*redirect.error);
  }

  // TODO(billing): the conversions back to the base currency run after the invoice exists at UnityFinance
  // (as Interkassa's bug B17): on a failure the player has a live payment page while billing answers 500.
  // The amount is the requested one converted from the base currency to itself (UnityFinancePp.cpp:163-166).
  const billing_api::Currency baseCurrency            = billing_.getExchange().getBaseCurrency();
  const boxpp::ServiceResult<std::int64_t> baseAmount = billing_.getExchange().toBase(requested.amount().value(), requested.currencyId());
  if (!baseAmount.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      conversionFailed(billing_, context, depositCurrency, *fromBaseToPsp.value, "to base currency funds: " + baseAmount.error->message()));
  }

  const boxpp::ServiceResult<std::int64_t> baseFee = billing_.getExchange().toBase(*fee.value, depositCurrency);
  if (!baseFee.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      conversionFailed(billing_, context, depositCurrency, *fee.value, "to base currency fee funds: " + baseFee.error->message()));
  }

  const std::optional<billing_api::Cents> amount         = payments::getCents(*baseAmount.value);
  const std::optional<billing_api::CentsOrZero> feeCents = payments::getCentsOrZero(*baseFee.value);
  const std::optional<billing_api::CentsOrZero> zero     = payments::getCentsOrZero(0);
  if (!amount || !feeCents || !zero)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("UnityFinance: the link row's amounts are out of range"));
  }

  const boxpp::ServiceResult<PaymentTransactionData> link = recordRow(billing_,
                                                                      NewPaymentTransactionData::Fields{
                                                                        .uuid         = context.transactionUuid(),
                                                                        .playerId     = context.profile().playerId(),
                                                                        .typeId       = billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
                                                                        .moneyTypeId  = requested.moneyTypeId(),
                                                                        .currencyId   = baseCurrency,
                                                                        .amount       = *amount,
                                                                        .fee          = *feeCents,
                                                                        .countryTax   = *zero,
                                                                        .resolutionId = std::nullopt,
                                                                        .pspId        = billing_api::PspId::UnityFinance,
                                                                        .playerPaymentMethodId = std::nullopt,
                                                                        .pspTransactionId      = std::nullopt,
                                                                        .requestToPsp          = payments::getPayload(dumped(nlohmann::json(form))),
                                                                        .pspResponse           = payments::getPayload(redirect.value->answer()),
                                                                        .commentary            = std::nullopt,
                                                                      });

  if (!link.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*link.error);
  }

  // TODO(billing): DepositStarted's url is a Url; today any Location (and the test builds' "DummyRedirectUrl")
  // was passed on as text. One that isn't an absolute URL is logged and left out here.
  const std::optional<billing_api::Url> url = billing_api::Url::create(redirect.value->location()).value;
  if (!url)
  {
    spdlog::error("[billing] UnityFinance's Location for {} is not a URL", std::string(context.transactionUuid().value()));
  }

  return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                .transactionUuid = context.transactionUuid(),
                                                                .url             = url,
                                                                .transactionId   = std::nullopt,
                                                              }),
                                                              "DepositStarted"));
}

std::optional<boxpp::ServiceError> UnityFinanceIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<UnityFinanceSettings>& configured = billing_.getSettings().psps().unityFinance();
  if (!configured)
  {
    return internal("UnityFinance is not configured");
  }

  const std::map<std::string, std::string> fields = interkassa::getDecodedBodyForm(request.body());
  // TODO(billing): review — changed from today: in test builds (__ALLOW_BOTS__) a webhook with is_test=true was
  // checked with the key "DummySecretKey" and the checkout "DummyCheckoutId" (UnityFinancePp.cpp:217-224, 280),
  // so anyone could approve a deposit there; here the configured ones always (HANDOVER S5).
  if (!unityFinanceWebhookSigned(fields, configured->signatureKey()))
  {
    return badRequest("failed signature check");
  }

  return std::nullopt;
}

std::optional<boxpp::ServiceError> UnityFinanceIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const std::optional<UnityFinanceSettings>& configured = billing_.getSettings().psps().unityFinance();
  if (!configured)
  {
    return internal("UnityFinance is not configured");
  }

  const std::map<std::string, std::string> fields                          = interkassa::getDecodedBodyForm(request.body());
  const boxpp::ServiceResult<UnityFinanceDepositNotification> notification = getNotification(fields);
  if (!notification.ok())
  {
    return notification.error;
  }

  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(notification.value->ikPmNo()).value;
  if (!uuid)
  {
    return badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + notification.value->ikPmNo());
  }

  return recordDepositCallback(billing_, *configured, *notification.value, fields, *uuid);
}

} // namespace billing::psps::unityfinance
