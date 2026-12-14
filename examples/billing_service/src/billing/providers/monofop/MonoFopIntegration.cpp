#include "billing/providers/monofop/MonoFopIntegration.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/money/Fees.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/monofop/MonoFopRows.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/storage/ProviderCatalog.hpp"
#include "billing/transport/FormEncoding.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/providers/MonoFopCastaPayAnswerValidator.hpp"
#include "generated/cpp/models/providers/MonoFopCastaPayDepositValidator.hpp"
#include "generated/cpp/models/providers/MonoFopSettings.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <boxpp/client/HttpClientResponse.hpp>

namespace billing::providers::monofop
{

namespace
{

// What today's provider threw: the core writes DepositLinkGenerationByPaymentProviderFailed with the text
// and answers 500 DepositPreparationFailed (DepositAPI.cpp:512-536).
Failure preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

// The provider's currencies (its hints rows) must include the base currency the deposit is asked in
// (MonoFopPp.cpp:489-499). TODO(billing): today these throw InternalErrorException(FundsInvalidCurrency),
// which the generic catch answers as DepositPreparationFailed; kept.
std::optional<Failure> baseCurrencyOffered(const Billing& billing, billing_api::Currency base) noexcept
{
  const Outcome<std::vector<ProviderHintsData>> hints = billing.storage().read<std::vector<ProviderHintsData>>(
    [](BillingTx& tx)
    {
      return storage::hintsOf(tx, billing_api::PspId::MonoFop);
    });
  if (!hints.ok())
  {
    return preparationFailed(hints.failure->description());
  }
  if (hints.value->empty())
  {
    return preparationFailed("failed to determine payment provider currencies");
  }
  const bool offered = std::any_of(hints.value->begin(),
                                   hints.value->end(),
                                   [base](const ProviderHintsData& row)
                                   {
                                     return row.currency_id() == base;
                                   });
  return offered ? std::nullopt : std::optional<Failure>(preparationFailed("no payment provider currency match for player's deposit currency"));
}

// The deposit's DepositRequestedByPlayer row, which the core committed.
Outcome<PaymentTransactionData> requestedRow(BillingTx& tx, const DepositContext& context) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> row = storage::rowById(tx, context.requested_row_id());
  if (!row.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*row.failure);
  }
  if (!*row.value)
  {
    return Outcome<PaymentTransactionData>::fail(internal("MonoFop: no DepositRequestedByPlayer row " + std::to_string(context.requested_row_id().value())));
  }
  return Outcome<PaymentTransactionData>::of(**row.value);
}

// A conversion failure: its row in its own transaction, then the Failure today's {"error": {16, …}} answer
// became (a 500 from the core, DepositAPI.cpp:188-200).
Failure conversionFailed(const Billing& billing,
                         const DepositContext& context,
                         billing_api::MoneyType moneyType,
                         billing_api::Currency currency,
                         std::int64_t cents,
                         const std::string& errorText) noexcept
{
  const Outcome<PaymentTransactionData> written = billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      const Outcome<PaymentTransactionData> requested = requestedRow(tx, context);
      if (!requested.ok())
      {
        return requested;
      }
      // The player's request, as the core kept it on the first row (today's body.dump()).
      const std::optional<billing_api::ProviderPayload>& request = requested.value->request_to_payment_provider();
      return recordConversionFailure(
        tx, billing.settings(), *requested.value, moneyType, currency, cents, request ? std::optional<std::string>(request->value()) : std::nullopt, errorText);
    });
  return written.ok() ? internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText) : *written.failure;
}

// The form CastaPay takes, keys in alphabetical order as today's std::map sends them.
std::map<std::string, std::string> castaPayFields(const MonoFopCastaPayDeposit& form) noexcept
{
  return std::map<std::string, std::string>{
    {"amount", form.amount()},
    {"email", form.email()},
    {"order_id", form.order_id().value()},
    {"redirect_url", form.redirect_url()},
    {"webhook_url", form.webhook_url()},
  };
}

// The one call to CastaPay. TODO(boxpp): form:: encoding: the client generator writes no form body, so
// CastaPayApi's createDepositLink is called here, through the transport. TODO(billing): today TLS
// verification is off for this call and it carries no authentication (MonoFopPp.cpp:526-541, bug #12); here
// the transport verifies, still without authentication.
Outcome<boxpp::HttpClientResponse> postToCastaPay(const Billing& billing, const MonoFopSettings& settings, const std::string& form) noexcept
{
  const std::shared_ptr<boxpp::HttpTransport>& transport = billing.transport();
  if (!transport)
  {
    return Outcome<boxpp::HttpClientResponse>::fail(preparationFailed("MonoFop: no HTTP transport"));
  }
  const boxpp::HttpClientResponse response = transport->post(std::string(settings.deposit_api_address().value()),
                                                             form,
                                                             "application/x-www-form-urlencoded",
                                                             std::map<std::string, std::string>{},
                                                             std::chrono::milliseconds(settings.timeout_ms()));
  if (response.statusCode != 200)
  {
    return Outcome<boxpp::HttpClientResponse>::fail(
      preparationFailed("error while creating MonoFop non-direct deposit URL: HTTP " + std::to_string(response.statusCode)));
  }
  return Outcome<boxpp::HttpClientResponse>::of(response);
}

// The payment page in CastaPay's answer (MonoFopPp.cpp:552-561).
Outcome<billing_api::Url> paymentPage(const boxpp::HttpClientResponse& response) noexcept
{
  const boxpp::CreateResult<MonoFopCastaPayAnswer> answer = modelOfJson<MonoFopCastaPayAnswer, MonoFopCastaPayAnswerValidator>(response.body);
  if (!answer.model)
  {
    return Outcome<billing_api::Url>::fail(preparationFailed("error while creating MonoFop non-direct deposit URL: " + answer.error.value_or("not an answer")));
  }
  if (!answer.model->status())
  {
    // TODO(billing): today the error body is read a second time, so it is empty in the log (bug #13); here
    // it isn't logged either.
    return Outcome<billing_api::Url>::fail(preparationFailed("error while creating MonoFop non-direct deposit URL: status is not true"));
  }
  if (!answer.model->data())
  {
    return Outcome<billing_api::Url>::fail(preparationFailed("error while creating MonoFop non-direct deposit URL: no data"));
  }
  // TODO(billing): today any text in `data` is sent to the player; here it must be an http(s) URL.
  const std::optional<billing_api::Url> page = billing_api::Url::create(*answer.model->data()).value;
  if (!page)
  {
    return Outcome<billing_api::Url>::fail(preparationFailed("error while creating MonoFop non-direct deposit URL: data is not a URL"));
  }
  return Outcome<billing_api::Url>::of(*page);
}

} // namespace

MonoFopIntegration::MonoFopIntegration(billing::Billing& billing) noexcept : billing_(billing)
{
}

billing_api::PspId MonoFopIntegration::provider() const noexcept
{
  return billing_api::PspId::MonoFop;
}

Outcome<DepositStarted> MonoFopIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<MonoFopSettings>& settings = billing_.settings().providers().mono_fop();
  if (!settings)
  {
    return Outcome<DepositStarted>::fail(preparationFailed("MonoFop is not configured"));
  }
  if (!context.request().customer_ip() && billing_.settings().require_real_ip())
  {
    // TODO(billing): today a BadRequestException(DepositEmptyXRealIp) thrown inside the provider, which the
    // generic catch turns into a 500 DepositPreparationFailed; kept. The IP is not sent. Today: MonoFopPp.cpp:445-448.
    return Outcome<DepositStarted>::fail(preparationFailed("X-Real-Ip is empty"));
  }
  const billing_api::Currency base = billing_.exchange().baseCurrency();
  if (const std::optional<Failure> notOffered = baseCurrencyOffered(billing_, base))
  {
    return Outcome<DepositStarted>::fail(*notOffered);
  }
  const Funds& requested                = context.request().funds();
  const Outcome<std::int64_t> converted = billing_.exchange().fromBaseToProvider(requested.amount().value(), requested.currency_id(), base);
  if (!converted.ok())
  {
    return Outcome<DepositStarted>::fail(conversionFailed(billing_,
                                                          context,
                                                          requested.money_type_id(),
                                                          requested.currency_id(),
                                                          requested.amount().value(),
                                                          "to payment currency funds: " + converted.failure->description()));
  }
  const Outcome<std::optional<PaymentProviderData>> providerRow = billing_.storage().read<std::optional<PaymentProviderData>>(
    [](BillingTx& tx)
    {
      return storage::provider(tx, billing_api::PspId::MonoFop);
    });
  if (!providerRow.ok())
  {
    return Outcome<DepositStarted>::fail(preparationFailed(providerRow.failure->description()));
  }
  if (!*providerRow.value)
  {
    return Outcome<DepositStarted>::fail(preparationFailed("no payment_provider row for MonoFop"));
  }
  // The fee is the payer's: grossed up and added to what CastaPay charges, never taken from the credit
  // (MonoFopPp.cpp:508-510). 1000 cents at 0.02 → 21 → "10.21". Today "%.2f" of converted/100 + fee/100.
  const std::int64_t fee = money::providerFee(**providerRow.value, *converted.value, true, true);
  if (!context.profile().email())
  {
    // TODO(billing): today DepositInsufficientData, thrown inside the provider, reaches the player as a generic
    // 500 DepositPreparationFailed (bug #17); kept. Today: MonoFopPp.cpp:512-517.
    return Outcome<DepositStarted>::fail(
      preparationFailed("failed to generate deposit link since no email found for playerId " + std::to_string(context.request().player_id().value())));
  }
  const boxpp::CreateResult<MonoFopCastaPayDeposit> form = MonoFopCastaPayDepositValidator::create(MonoFopCastaPayDeposit::Fields{
    .amount       = money::decimalText(*converted.value + fee),
    .email        = std::string(context.profile().email()->value()),
    .order_id     = context.transaction_uuid(),
    .redirect_url = std::string(settings->result_url().value()) + context.transaction_uuid().value(),
    .webhook_url  = std::string(settings->deposit_webhook_url().value()),
  });
  if (!form.model)
  {
    return Outcome<DepositStarted>::fail(preparationFailed("MonoFop deposit form: " + form.error.value_or("refused")));
  }
  // Values percent-encoded as cpprest's encode_data_string does (RFC 3986 unreserved kept).
  const std::string encoded                         = encodeForm(castaPayFields(*form.model));
  const Outcome<boxpp::HttpClientResponse> answered = postToCastaPay(billing_, *settings, encoded);
  if (!answered.ok())
  {
    return Outcome<DepositStarted>::fail(*answered.failure);
  }
  const Outcome<billing_api::Url> page = paymentPage(*answered.value);
  if (!page.ok())
  {
    return Outcome<DepositStarted>::fail(*page.failure);
  }
  const Outcome<std::int64_t> baseAmount = billing_.exchange().toBase(*converted.value, base);
  if (!baseAmount.ok())
  {
    return Outcome<DepositStarted>::fail(
      conversionFailed(billing_, context, requested.money_type_id(), base, *converted.value, "to base currency funds: " + baseAmount.failure->description()));
  }
  const Outcome<std::int64_t> baseFee = billing_.exchange().toBase(fee, base);
  if (!baseFee.ok())
  {
    return Outcome<DepositStarted>::fail(
      conversionFailed(billing_, context, requested.money_type_id(), base, fee, "to base currency fee funds: " + baseFee.failure->description()));
  }
  const std::optional<billing_api::Cents> linkAmount    = payments::cents(*baseAmount.value);
  const std::optional<billing_api::CentsOrZero> linkFee = payments::centsOrZero(*baseFee.value);
  if (!linkAmount || !linkFee)
  {
    return Outcome<DepositStarted>::fail(preparationFailed("MonoFop: a converted amount or fee breaks its type"));
  }
  const std::string& answerText                = answered.value->body;
  const Outcome<PaymentTransactionData> linked = billing_.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      const Outcome<PaymentTransactionData> previous = requestedRow(tx, context);
      if (!previous.ok())
      {
        return previous;
      }
      // The row being built: the request's fields with the link's. No provider id: Monobank's invoice id
      // comes with the first webhook.
      NewPaymentTransactionData::Fields fields = payments::nextRowFields(*previous.value, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);
      fields.currency_id                       = base;
      fields.amount                            = *linkAmount;
      fields.fee                               = *linkFee;
      fields.request_to_payment_provider       = payments::payload(encoded);
      // Today CastaPay's JSON parsed and serialised again; here as received.
      fields.payment_provider_response             = payments::payload(answerText);
      const Outcome<NewPaymentTransactionData> row = payments::newRow(fields);
      if (!row.ok())
      {
        return Outcome<PaymentTransactionData>::fail(*row.failure);
      }
      return payments::record(tx, billing_.settings(), *row.value);
    });
  if (!linked.ok())
  {
    return Outcome<DepositStarted>::fail(*linked.failure);
  }
  return Outcome<DepositStarted>::of(expectValid(DepositStartedValidator::create(DepositStarted::Fields{
                                                   .transaction_uuid = context.transaction_uuid(),
                                                   .url              = *page.value,
                                                   .transaction_id   = std::nullopt,
                                                 }),
                                                 "DepositStarted"));
}

} // namespace billing::providers::monofop
