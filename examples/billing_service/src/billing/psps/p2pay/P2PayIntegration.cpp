#include "billing/psps/p2pay/P2PayIntegration.hpp"

#include "BillingService.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/money/Fees.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/psps/p2pay/P2PayAmounts.hpp"
#include "billing/psps/p2pay/P2PayConversionFailure.hpp"
#include "billing/psps/p2pay/P2PaySignature.hpp"
#include "billing/psps/p2pay/P2PayWebhooks.hpp"
#include "billing/psps/p2pay/P2PayWidget.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/transport/PspClientSettings.hpp"
#include "generated/cpp/clients/P2PayApiApiClient.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/psps/P2PaySearchRequestCreatedValidator.hpp"
#include "generated/cpp/models/psps/P2PaySearchRequestValidator.hpp"
#include "generated/cpp/models/psps/P2PaySettings.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::psps::p2pay
{

namespace
{

/// The client of P2Pay's API, or null without settings. No signing transport: the call has no
/// authentication. TODO(billing): today no timeout is set (cpprestsdk's default, 30 s), and the call
/// blocks the request's thread; 30 s here too.
std::shared_ptr<billing_api::P2PayApiApiClient> clientOf(BillingService& billing) noexcept
{
  const std::optional<P2PaySettings>& settings = billing.settings().psps().p2pay();
  if (!settings)
  {
    return nullptr;
  }

  return std::make_shared<billing_api::P2PayApiApiClient>(billing.clientTransport(),
                                                          pspClientSettings(settings->deposit_api_address(), std::chrono::milliseconds(30000)));
}

/// What today's requestDeposit throws: the core records DepositLinkGenerationByPaymentProviderFailed with
/// the text and answers 500 DepositPreparationFailed (DepositAPI.cpp:512-538).
boxpp::ServiceResult<DepositStarted> thrown(const std::string& text) noexcept
{
  return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositPreparationFailed, text));
}

/// P2Pay's catalog row, once its currencies are known to include UAH (today's getPspCurrencies
/// check, P2PayPp.cpp:96-107, then calculateFee's provider row).
boxpp::ServiceResult<PspData> p2payPsp(BillingTx& tx) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hints = tx.hintsOf(billing_api::PspId::P2Pay);
  if (!hints.ok())
  {
    return boxpp::ServiceResult<PspData>::ofError(boxpp::errorOf(hints));
  }

  if (hints.value->empty())
  {
    // TODO(billing): today InternalErrorException(FundsInvalidCurrency), which the core turns into
    // DepositPreparationFailed like any throw; the code is lost there too. Today: P2PayPp.cpp:97-100.
    return boxpp::ServiceResult<PspData>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "failed to determine payment provider currencies"));
  }

  const bool takesUah = std::any_of(hints.value->begin(),
                                    hints.value->end(),
                                    [](const PspHintsData& row)
                                    {
                                      return row.currency_id() == billing_api::Currency::UAH;
                                    });

  if (!takesUah)
  {
    return boxpp::ServiceResult<PspData>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "no payment provider currency match for player's deposit currency"));
  }

  const boxpp::StorageResult<std::optional<PspData>> row = tx.psp(billing_api::PspId::P2Pay);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PspData>::ofError(boxpp::errorOf(row));
  }

  if (!*row.value)
  {
    return boxpp::ServiceResult<PspData>::ofError(internal(billing_api::DepositErrorCode::DepositPreparationFailed, "no payment provider P2Pay"));
  }

  return boxpp::ServiceResult<PspData>::of(**row.value);
}

/// The deposit's latest row, locked (the DepositRequestedByPlayer row the core committed).
boxpp::ServiceResult<PaymentTransactionData> depositRow(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
  if (!latest.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(latest));
  }

  if (!*latest.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(internal("no payment transaction " + uuid.value()));
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(**latest.value);
}

/// A failed conversion (today's depositCurrencyConversionFail): its row, then Internal
/// DepositCurrencyConversionFailed (today's {"error": …} answer, a 500 at the core).
boxpp::ServiceResult<DepositStarted> conversionFailed(BillingService& billing,
                                                      const boxpp::Uuid& uuid,
                                                      const std::string& requestJson,
                                                      billing_api::Currency currency,
                                                      std::int64_t cents,
                                                      const std::string& text) noexcept
{
  const boxpp::ServiceResult<PaymentTransactionData> recorded = billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> previous = depositRow(tx, uuid);
      if (!previous.ok())
      {
        return previous;
      }

      return recordConversionFailure(tx, billing.settings(), *previous.value, currency, cents, requestJson, text);
    });

  if (!recorded.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*recorded.error);
  }

  return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
}

} // namespace

P2PayIntegration::P2PayIntegration(BillingService& billing) noexcept : billing_(billing), client_(clientOf(billing))
{
}

billing_api::PspId P2PayIntegration::psp() const noexcept
{
  return billing_api::PspId::P2Pay;
}

boxpp::ServiceResult<DepositStarted> P2PayIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<P2PaySettings>& settings = billing_.settings().psps().p2pay();
  if (!settings || !client_)
  {
    return thrown("P2Pay is not configured");
  }

  // TODO(billing): today BadRequestException(DepositEmptyXRealIp) thrown here, which the core records and
  // answers as 500 DepositPreparationFailed like any throw; kept. "Required" is today's ip_data.api_key !=
  // "INVALID_IP_DATA_API_KEY" (require_real_ip). The IP is not sent to P2Pay. Today: P2PayPp.cpp:52-55.
  if (!context.request().customer_ip() && billing_.settings().require_real_ip())
  {
    return thrown("X-Real-Ip is empty");
  }

  const boxpp::ServiceResult<PspData> catalogRow = billing_.storage().read<PspData>(
    [](BillingTx& tx)
    {
      return p2payPsp(tx);
    });

  if (!catalogRow.ok())
  {
    return thrown(catalogRow.error->message());
  }

  const Funds& requested                      = context.request().funds();
  const std::int64_t requestedCents           = requested.amount().value();
  const boxpp::Uuid& uuid                     = context.transaction_uuid();
  const std::string requestJson               = jsonOf<DepositRequest, DepositRequestValidator>(context.request());
  const billing_api::Currency depositCurrency = billing_api::Currency::UAH; // today's hard-coded depositCurrency (P2PayPp.cpp:102-103)

  const boxpp::ServiceResult<std::int64_t> converted = billing_.exchange().fromBaseToPsp(requestedCents, requested.currency_id(), depositCurrency);
  if (!converted.ok())
  {
    return conversionFailed(billing_, uuid, requestJson, requested.currency_id(), requestedCents, "to payment currency funds: " + converted.error->message());
  }

  const std::int64_t fee = money::pspFee(*catalogRow.value, *converted.value, true, true);

  const boxpp::CreateResult<P2PaySearchRequest> search = P2PaySearchRequestValidator::create({
    .merchantId        = settings->merchant_id(),
    .internalClientId  = std::to_string(context.profile().player_id().value()),
    .countryId         = settings->country_id(),
    .buyCurrencyId     = settings->buy_currency_id(),
    .sellCurrencyId    = sellCurrencyId(depositCurrency),
    .amount            = searchAmount(*converted.value, fee),
    .allowAmountChange = false,
    .webhookUrl        = std::string(settings->deposit_webhook_url().value()),
  });

  if (!search.model)
  {
    return thrown("P2Pay deposit error: " + search.error.value_or(""));
  }

  // TODO(billing): today the call is made with TLS certificate validation off (bug 8); boxpp's transport
  // verifies. Today: P2PayPp.cpp:122.
  const boxpp::ClientResult<P2PaySearchRequestCreated> answer = client_->createSearchRequest(search.model->fields());
  if (!answer.ok() || !answer.data)
  {
    return thrown("P2Pay deposit error: " + answer.error.value_or("HTTP " + std::to_string(answer.statusCode)));
  }

  const P2PaySearchRequestCreated& created = *answer.data;
  const std::string redirectUrl = widgetUrl(created.paymentUrl().value_or(""), widgetLanguage(settings->available_languages(), context.profile().language()));

  // TODO(billing): the amount recorded is the UAH amount converted back to the base currency, which may
  // differ from the request by a cent; kept. Today: P2PayPp.cpp:158.
  const boxpp::ServiceResult<std::int64_t> baseAmount = billing_.exchange().toBase(*converted.value, depositCurrency);
  if (!baseAmount.ok())
  {
    return conversionFailed(billing_, uuid, requestJson, depositCurrency, *converted.value, "to base currency funds: " + baseAmount.error->message());
  }

  const boxpp::ServiceResult<std::int64_t> baseFee = billing_.exchange().toBase(fee, depositCurrency);
  if (!baseFee.ok())
  {
    return conversionFailed(billing_, uuid, requestJson, depositCurrency, fee, "to base currency fee funds: " + baseFee.error->message());
  }

  const std::string sentJson                                = jsonOf<P2PaySearchRequest, P2PaySearchRequestValidator>(*search.model);
  const std::string answeredJson                            = jsonOf<P2PaySearchRequestCreated, P2PaySearchRequestCreatedValidator>(created);
  const boxpp::ServiceResult<PaymentTransactionData> linked = billing_.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> previous = depositRow(tx, uuid);
      if (!previous.ok())
      {
        return previous;
      }

      const std::optional<billing_api::Cents> rowAmount    = payments::cents(*baseAmount.value);
      const std::optional<billing_api::CentsOrZero> rowFee = payments::centsOrZero(*baseFee.value);
      if (!rowAmount || !rowFee)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          internal("P2Pay link amounts are out of range: " + std::to_string(*baseAmount.value) + ", fee " + std::to_string(*baseFee.value)));
      }

      NewPaymentTransactionData::Fields fields = payments::nextRowFields(*previous.value, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);
      fields.currency_id                       = billing_.exchange().baseCurrency();
      fields.amount                            = *rowAmount;
      fields.fee                               = *rowFee;
      fields.psp_id                            = billing_api::PspId::P2Pay;
      // TODO(billing): an id that isn't a PspTxId (empty, past 255 characters) is not recorded, so no webhook
      // finds the payment; today an empty id was stored and matched an empty searchRequestId (bug 2).
      fields.psp_transaction_id                                 = payments::pspTxId(created.id());
      fields.request_to_psp                                     = payments::payload(sentJson);
      fields.psp_response                                       = payments::payload(answeredJson);
      const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::newRow(fields);
      if (!row.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
      }

      return payments::record(tx, billing_.settings(), *row.value);
    });

  if (!linked.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*linked.error);
  }

  // TODO(billing): a widget URL that isn't a Url (no paymentUrl in the answer gives "&lang=…") is answered
  // without one; today the text was answered as it was. Today: P2PayPp.cpp:144, 156, 198.
  const boxpp::CreateResult<DepositStarted> started = DepositStartedValidator::create({
    .transaction_uuid = uuid,
    .url              = billing_api::Url::create(redirectUrl).value,
    .transaction_id   = std::nullopt,
  });

  if (!started.model)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal("DepositStarted: " + started.error.value_or("")));
  }

  return boxpp::ServiceResult<DepositStarted>::of(*started.model);
}

std::optional<boxpp::ServiceError> P2PayIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<P2PaySettings>& settings = billing_.settings().psps().p2pay();
  if (!settings)
  {
    return internal("P2Pay is not configured");
  }

  const boxpp::ServiceResult<P2PayDepositWebhook> webhook = webhookOf(request.body());
  if (!webhook.ok())
  {
    return webhook.error;
  }

  // TODO(billing): review — changed from today: the check was inverted, so any unsigned webhook credited
  // its deposit (bug 1); here a webhook must carry P2Pay's signature. Today: P2PayPp.cpp:283-286.
  if (!signedByP2Pay(webhook.value->data().value_or(""), webhook.value->signature().value_or(""), settings->public_key()))
  {
    return badRequest("failed signature check");
  }

  return std::nullopt;
}

std::optional<boxpp::ServiceError> P2PayIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::ServiceResult<P2PayDepositWebhook> webhook = webhookOf(request.body());
  if (!webhook.ok())
  {
    return webhook.error;
  }

  const boxpp::ServiceResult<P2PayDepositWebhookData> signedData = signedDataOf(*webhook.value);
  if (!signedData.ok())
  {
    return signedData.error;
  }

  const std::string searchRequestId               = signedData.value->searchRequestId().value_or("");
  const std::optional<billing_api::PspTxId> pspId = payments::pspTxId(searchRequestId);
  if (!pspId)
  {
    return badRequest("failed to find transaction by uuid: " + searchRequestId);
  }

  return recordDepositCallback(billing_, *pspId, signedData.value->status().value_or(""), request.body());
}

} // namespace billing::psps::p2pay
