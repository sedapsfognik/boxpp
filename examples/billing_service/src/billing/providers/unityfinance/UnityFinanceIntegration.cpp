#include "billing/providers/unityfinance/UnityFinanceIntegration.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/money/Fees.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/unityfinance/UnityFinanceProcessCall.hpp"
#include "billing/providers/unityfinance/UnityFinanceSignature.hpp"
#include "billing/providers/unityfinance/UnityFinanceStatuses.hpp"
#include "billing/storage/ProviderCatalog.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/UnityFinancePaymentMethodConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/Funds.hpp"
#include "generated/cpp/models/providers/UnityFinanceProcessRequestValidator.hpp"
#include "generated/cpp/models/providers/UnityFinanceRedirectValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "generated/cpp/types/Url.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::providers::unityfinance
{

namespace
{

// The invoice currency: always EUR (UnityFinancePp.cpp:102), not the provider row's currency. The hints must
// list it all the same.
constexpr billing_api::Currency depositCurrency = billing_api::Currency::EUR;

BillingFailure preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

std::string dumped(const nlohmann::json& json) noexcept
{
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// The process call's form fields, in the names UnityFinance reads. TODO(boxpp): form:: encoding.
std::map<std::string, std::string> formOf(const UnityFinanceProcessRequest& request) noexcept
{
  std::map<std::string, std::string> form{
    {"ik_act", std::string(UnityFinanceProcessRequest::ik_act())},
    {"ik_am", request.ik_am()},
    {"ik_co_id", request.ik_co_id()},
    {"ik_cur", request.ik_cur()},
    {"ik_customer_email", std::string(request.ik_customer_email().value())},
    {"ik_desc", request.ik_desc()},
    {"ik_ia_u", std::string(request.ik_ia_u().value())},
    {"ik_payment_currency", request.ik_payment_currency()},
    {"ik_payment_method", request.ik_payment_method()},
    {"ik_pm_no", std::string(request.ik_pm_no().value())},
    {"ik_result_url", std::string(request.ik_result_url().value())},
  };
  if (request.ik_sign())
  {
    form.insert_or_assign("ik_sign", *request.ik_sign());
  }
  return form;
}

/// Whether the provider's hints list `currency` (today's getPaymentProviderCurrencies check,
/// UnityFinancePp.cpp:95-106). TODO(billing): review — changed from today: today's exceptions here carried
/// a null JSON that made their constructor throw (as Interkassa's bug B6), so the text the core stored was
/// nlohmann's; here it is the text today's code meant.
std::optional<BillingFailure> checkCurrencies(Billing& billing) noexcept
{
  const Outcome<std::vector<ProviderHintsData>> hints = billing.storage().read<std::vector<ProviderHintsData>>(
    [](BillingTx& tx)
    {
      return storage::hintsOf(tx, billing_api::PspId::UnityFinance);
    });
  if (!hints.ok())
  {
    return *hints.failure;
  }
  if (hints.value->empty())
  {
    return preparationFailed("failed to determine payment provider currencies");
  }
  const bool listed = std::any_of(hints.value->begin(),
                                  hints.value->end(),
                                  [](const ProviderHintsData& row)
                                  {
                                    return row.currency_id() == depositCurrency;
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
Outcome<std::int64_t> feeOf(Billing& billing, std::int64_t cents) noexcept
{
  const Outcome<std::optional<PaymentProviderData>> provider = billing.storage().read<std::optional<PaymentProviderData>>(
    [](BillingTx& tx)
    {
      return storage::provider(tx, billing_api::PspId::UnityFinance);
    });
  if (!provider.ok())
  {
    return Outcome<std::int64_t>::fail(*provider.failure);
  }
  if (!provider.value->has_value())
  {
    return Outcome<std::int64_t>::fail(preparationFailed("no payment_provider row for UnityFinance"));
  }
  return Outcome<std::int64_t>::of(money::providerFee(**provider.value, cents, true, true));
}

/// Appends one row of the deposit in its own transaction.
Outcome<PaymentTransactionData> recordRow(Billing& billing, const NewPaymentTransactionData::Fields& fields) noexcept
{
  const Outcome<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*row.failure);
  }
  return billing.storage().write<PaymentTransactionData>(
    [&billing, &row](BillingTx& tx)
    {
      return payments::record(tx, billing.settings(), *row.value);
    });
}

/// Today's depositCurrencyConversionFail (UnityFinancePp.cpp:60-93): a DepositCurrencyConversionFailed row
/// for `cents` of `currency` (no balance effect), the request as the player sent it and the error text; the
/// answer is Internal DepositCurrencyConversionFailed (today's 500).
BillingFailure
conversionFailed(Billing& billing, const DepositContext& context, billing_api::Currency currency, std::int64_t cents, const std::string& errorText) noexcept
{
  const std::optional<billing_api::Cents> amount     = payments::cents(cents);
  const std::optional<billing_api::CentsOrZero> zero = payments::centsOrZero(0);
  if (!amount || !zero)
  {
    return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText);
  }
  const Outcome<PaymentTransactionData> recorded =
    recordRow(billing,
              NewPaymentTransactionData::Fields{
                .uuid                            = context.transaction_uuid(),
                .player_id                       = context.profile().player_id(),
                .type_id                         = billing_api::TransactionType::DepositCurrencyConversionFailed,
                .money_type_id                   = context.request().funds().money_type_id(),
                .currency_id                     = currency,
                .amount                          = *amount,
                .fee                             = *zero,
                .country_tax                     = *zero,
                .resolution_id                   = std::nullopt,
                .psp_id                          = billing_api::PspId::UnityFinance,
                .player_payment_method_id        = std::nullopt,
                .payment_provider_transaction_id = std::nullopt,
                .request_to_payment_provider     = payments::payload(jsonOf<DepositRequest, DepositRequestValidator>(context.request())),
                .payment_provider_response       = payments::payload(errorText),
                .commentary                      = std::nullopt,
              });
  if (!recorded.ok())
  {
    return *recorded.failure;
  }
  return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText);
}

/// The invoice: every field but the signature (UnityFinancePp.cpp:138-149).
boxpp::CreateResult<UnityFinanceProcessRequest>
invoiceOf(const UnityFinanceSettings& settings, const DepositContext& context, const billing_api::EmailAddress& email, std::int64_t totalCents) noexcept
{
  const std::string uuid                          = std::string(context.transaction_uuid().value());
  const std::optional<billing_api::Url> resultUrl = billing_api::Url::create(std::string(settings.result_url().value()) + uuid).value;
  if (!resultUrl)
  {
    return boxpp::CreateResult<UnityFinanceProcessRequest>{
      .model = nullptr,
      .error = "the result URL with the uuid is not a URL",
    };
  }
  return UnityFinanceProcessRequestValidator::create(UnityFinanceProcessRequest::Fields{
    .ik_am               = money::decimalText(totalCents),
    .ik_co_id            = settings.checkout_id(),
    .ik_cur              = billing_api::toStringStd(depositCurrency),
    .ik_customer_email   = email,
    .ik_desc             = settings.deposit_description(),
    .ik_ia_u             = settings.deposit_webhook_url(),
    .ik_payment_currency = billing_api::toStringStd(depositCurrency),
    .ik_payment_method   = billing_api::toStringStd(paymentMethodOf(context.request().platform())),
    .ik_pm_no            = context.transaction_uuid(),
    .ik_result_url       = *resultUrl,
    .ik_sign             = std::nullopt,
  });
}

} // namespace

UnityFinanceIntegration::UnityFinanceIntegration(billing::Billing& billing) noexcept : billing_(billing)
{
}

billing_api::PspId UnityFinanceIntegration::provider() const noexcept
{
  return billing_api::PspId::UnityFinance;
}

Outcome<DepositStarted> UnityFinanceIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<UnityFinanceSettings>& configured = billing_.settings().providers().unity_finance();
  if (!configured)
  {
    return Outcome<DepositStarted>::fail(preparationFailed("UnityFinance is not configured"));
  }
  const UnityFinanceSettings& settings = *configured;
  if (const std::optional<BillingFailure> refused = checkCurrencies(billing_))
  {
    return Outcome<DepositStarted>::fail(*refused);
  }
  const std::optional<billing_api::EmailAddress>& email = context.profile().email();
  if (!email)
  {
    return Outcome<DepositStarted>::fail(
      preparationFailed("failed to generate deposit link since no email found for playerId " + context.profile().player_id().toString()));
  }

  const Funds& requested                = context.request().funds();
  const Outcome<std::int64_t> converted = billing_.exchange().fromBaseToProvider(requested.amount().value(), requested.currency_id(), depositCurrency);
  if (!converted.ok())
  {
    return Outcome<DepositStarted>::fail(conversionFailed(
      billing_, context, requested.currency_id(), requested.amount().value(), "to payment currency funds: " + converted.failure->description()));
  }
  const Outcome<std::int64_t> fee = feeOf(billing_, *converted.value);
  if (!fee.ok())
  {
    return Outcome<DepositStarted>::fail(*fee.failure);
  }

  const boxpp::CreateResult<UnityFinanceProcessRequest> invoice = invoiceOf(settings, context, *email, *converted.value + *fee.value);
  if (!invoice.model)
  {
    return Outcome<DepositStarted>::fail(preparationFailed("UnityFinance invoice: " + invoice.error.value_or("")));
  }
  std::map<std::string, std::string> form    = formOf(*invoice.model);
  const std::optional<std::string> signature = unityFinanceSignature(form, settings.signature_key());
  if (!signature)
  {
    return Outcome<DepositStarted>::fail(preparationFailed("UnityFinance signature: OpenSSL failed"));
  }
  form.insert_or_assign("ik_sign", *signature);

  // Test builds only (today's __ALLOW_BOTS__): no call, a dummy URL (UnityFinancePp.cpp:152-160).
  const bool isTest = billing_.settings().allow_test_mode() && context.request().is_test().value_or(false);
  const Outcome<UnityFinanceRedirect> redirect =
    isTest ? Outcome<UnityFinanceRedirect>::of(expectValid(UnityFinanceRedirectValidator::create(UnityFinanceRedirect::Fields{
                                                             .location = "DummyRedirectUrl",
                                                             .answer   = "null",
                                                           }),
                                                           "UnityFinanceRedirect"))
           : requestRedirectUrl(billing_.transport(), settings, form);
  if (!redirect.ok())
  {
    return Outcome<DepositStarted>::fail(*redirect.failure);
  }

  // TODO(billing): the conversions back to the base currency run after the invoice exists at UnityFinance
  // (as Interkassa's bug B17): on a failure the player has a live payment page while billing answers 500.
  // The amount is the requested one converted from the base currency to itself (UnityFinancePp.cpp:163-166).
  const billing_api::Currency base       = billing_.exchange().baseCurrency();
  const Outcome<std::int64_t> baseAmount = billing_.exchange().toBase(requested.amount().value(), requested.currency_id());
  if (!baseAmount.ok())
  {
    return Outcome<DepositStarted>::fail(
      conversionFailed(billing_, context, depositCurrency, *converted.value, "to base currency funds: " + baseAmount.failure->description()));
  }
  const Outcome<std::int64_t> baseFee = billing_.exchange().toBase(*fee.value, depositCurrency);
  if (!baseFee.ok())
  {
    return Outcome<DepositStarted>::fail(
      conversionFailed(billing_, context, depositCurrency, *fee.value, "to base currency fee funds: " + baseFee.failure->description()));
  }

  const std::optional<billing_api::Cents> amount         = payments::cents(*baseAmount.value);
  const std::optional<billing_api::CentsOrZero> feeCents = payments::centsOrZero(*baseFee.value);
  const std::optional<billing_api::CentsOrZero> zero     = payments::centsOrZero(0);
  if (!amount || !feeCents || !zero)
  {
    return Outcome<DepositStarted>::fail(preparationFailed("UnityFinance: the link row's amounts are out of range"));
  }
  const Outcome<PaymentTransactionData> link = recordRow(billing_,
                                                         NewPaymentTransactionData::Fields{
                                                           .uuid                     = context.transaction_uuid(),
                                                           .player_id                = context.profile().player_id(),
                                                           .type_id                  = billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
                                                           .money_type_id            = requested.money_type_id(),
                                                           .currency_id              = base,
                                                           .amount                   = *amount,
                                                           .fee                      = *feeCents,
                                                           .country_tax              = *zero,
                                                           .resolution_id            = std::nullopt,
                                                           .psp_id                   = billing_api::PspId::UnityFinance,
                                                           .player_payment_method_id = std::nullopt,
                                                           .payment_provider_transaction_id = std::nullopt,
                                                           .request_to_payment_provider     = payments::payload(dumped(nlohmann::json(form))),
                                                           .payment_provider_response       = payments::payload(redirect.value->answer()),
                                                           .commentary                      = std::nullopt,
                                                         });
  if (!link.ok())
  {
    return Outcome<DepositStarted>::fail(*link.failure);
  }

  // TODO(billing): DepositStarted's url is a Url; today any Location (and the test builds' "DummyRedirectUrl")
  // was passed on as text. One that isn't an absolute URL is logged and left out here.
  const std::optional<billing_api::Url> url = billing_api::Url::create(redirect.value->location()).value;
  if (!url)
  {
    spdlog::error("[billing] UnityFinance's Location for {} is not a URL", std::string(context.transaction_uuid().value()));
  }
  return Outcome<DepositStarted>::of(expectValid(DepositStartedValidator::create(DepositStarted::Fields{
                                                   .transaction_uuid = context.transaction_uuid(),
                                                   .url              = url,
                                                   .transaction_id   = std::nullopt,
                                                 }),
                                                 "DepositStarted"));
}

} // namespace billing::providers::unityfinance
