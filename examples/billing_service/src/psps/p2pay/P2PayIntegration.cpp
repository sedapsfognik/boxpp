#include "psps/p2pay/P2PayIntegration.hpp"

#include "billing/payments/Recorder.hpp"
#include "generated/cpp/clients/P2PayApiApiClient.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/psps/P2PaySearchRequestCreatedValidator.hpp"
#include "generated/cpp/models/psps/P2PaySearchRequestValidator.hpp"
#include "generated/cpp/models/psps/P2PaySettings.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Fees.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/p2pay/P2PayAmounts.hpp"
#include "psps/p2pay/P2PayConversionFailure.hpp"
#include "psps/p2pay/P2PaySignature.hpp"
#include "psps/p2pay/P2PayWebhooks.hpp"
#include "psps/p2pay/P2PayWidget.hpp"
#include "psps/transport/PspClientSettings.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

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
std::shared_ptr<billing_api::P2PayApiApiClient> getClient(BillingService& billing) noexcept
{
  const std::optional<P2PaySettings>& settings = billing.getSettings().psps().p2pay();
  if (!settings)
  {
    return nullptr;
  }

  return std::make_shared<billing_api::P2PayApiApiClient>(billing.clientTransport(),
                                                          getPspClientSettings(settings->deposit_api_address(), std::chrono::milliseconds(30000)));
}

/// What today's requestDeposit throws: the core records DepositLinkGenerationByPaymentProviderFailed with
/// the text and answers 500 DepositPreparationFailed (DepositAPI.cpp:512-538).
boxpp::ServiceResult<DepositStarted> thrown(const std::string& text) noexcept
{
  return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositPreparationFailed, text));
}

/// P2Pay's catalog row, once its currencies are known to include UAH (today's getPspCurrencies
/// check, P2PayPp.cpp:96-107, then calculateFee's provider row).
boxpp::ServiceResult<PspData> getP2payPsp(BillingTx& tx) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = tx.getHintsOf(billing_api::PspId::P2Pay);
  if (!hintsOf.ok())
  {
    return boxpp::ServiceResult<PspData>::ofError(boxpp::errorOf(hintsOf));
  }

  if (hintsOf.value->empty())
  {
    // TODO(billing): today InternalErrorException(FundsInvalidCurrency), which the core turns into
    // DepositPreparationFailed like any throw; the code is lost there too. Today: P2PayPp.cpp:97-100.
    return boxpp::ServiceResult<PspData>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "failed to determine payment provider currencies"));
  }

  const bool takesUah = std::any_of(hintsOf.value->begin(),
                                    hintsOf.value->end(),
                                    [](const PspHintsData& row)
                                    {
                                      return row.currency_id() == billing_api::Currency::UAH;
                                    });

  if (!takesUah)
  {
    return boxpp::ServiceResult<PspData>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "no payment provider currency match for player's deposit currency"));
  }

  const boxpp::StorageResult<std::optional<PspData>> psp = tx.getPsp(billing_api::PspId::P2Pay);
  if (!psp.ok())
  {
    return boxpp::ServiceResult<PspData>::ofError(boxpp::errorOf(psp));
  }

  if (!*psp.value)
  {
    return boxpp::ServiceResult<PspData>::ofError(internal(billing_api::DepositErrorCode::DepositPreparationFailed, "no payment provider P2Pay"));
  }

  return boxpp::ServiceResult<PspData>::of(**psp.value);
}

/// The deposit's latest row, locked (the DepositRequestedByPlayer row the core committed).
boxpp::ServiceResult<PaymentTransactionData> getDepositRow(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(uuid);
  if (!latestRowLocked.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(internal("no payment transaction " + uuid.value()));
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(**latestRowLocked.value);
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
  const boxpp::ServiceResult<PaymentTransactionData> recorded = billing.getStorage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> depositRow = getDepositRow(tx, uuid);
      if (!depositRow.ok())
      {
        return depositRow;
      }

      return recordConversionFailure(tx, billing.getSettings(), *depositRow.value, currency, cents, requestJson, text);
    });

  if (!recorded.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*recorded.error);
  }

  return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
}

} // namespace

P2PayIntegration::P2PayIntegration(BillingService& billing) noexcept : billing_(billing), client_(getClient(billing))
{
}

billing_api::PspId P2PayIntegration::getPsp() const noexcept
{
  return billing_api::PspId::P2Pay;
}

boxpp::ServiceResult<DepositStarted> P2PayIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<P2PaySettings>& settings = billing_.getSettings().psps().p2pay();
  if (!settings || !client_)
  {
    return thrown("P2Pay is not configured");
  }

  // TODO(billing): today BadRequestException(DepositEmptyXRealIp) thrown here, which the core records and
  // answers as 500 DepositPreparationFailed like any throw; kept. "Required" is today's ip_data.api_key !=
  // "INVALID_IP_DATA_API_KEY" (require_real_ip). The IP is not sent to P2Pay. Today: P2PayPp.cpp:52-55.
  if (!context.request().customer_ip() && billing_.getSettings().require_real_ip())
  {
    return thrown("X-Real-Ip is empty");
  }

  const boxpp::ServiceResult<PspData> catalogRow = billing_.getStorage().read<PspData>(
    [](BillingTx& tx)
    {
      return getP2payPsp(tx);
    });

  if (!catalogRow.ok())
  {
    return thrown(catalogRow.error->message());
  }

  const Funds& requested                      = context.request().funds();
  const std::int64_t requestedCents           = requested.amount().value();
  const boxpp::Uuid& uuid                     = context.transaction_uuid();
  const std::string json                      = getJson<DepositRequest, DepositRequestValidator>(context.request());
  const billing_api::Currency depositCurrency = billing_api::Currency::UAH; // today's hard-coded depositCurrency (P2PayPp.cpp:102-103)

  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp = billing_.getExchange().getFromBaseToPsp(requestedCents, requested.currency_id(), depositCurrency);
  if (!fromBaseToPsp.ok())
  {
    return conversionFailed(billing_, uuid, json, requested.currency_id(), requestedCents, "to payment currency funds: " + fromBaseToPsp.error->message());
  }

  const std::int64_t fee = money::getPspFee(*catalogRow.value, *fromBaseToPsp.value, true, true);

  const boxpp::CreateResult<P2PaySearchRequest> search = P2PaySearchRequestValidator::create({
    .merchantId        = settings->merchant_id(),
    .internalClientId  = std::to_string(context.profile().player_id().value()),
    .countryId         = settings->country_id(),
    .buyCurrencyId     = settings->buy_currency_id(),
    .sellCurrencyId    = getSellCurrencyId(depositCurrency),
    .amount            = getAmount(*fromBaseToPsp.value, fee),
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

  const std::string widgetUrl =
    getWidgetUrl(created.paymentUrl().value_or(""), getWidgetLanguage(settings->available_languages(), context.profile().language()));

  // TODO(billing): the amount recorded is the UAH amount converted back to the base currency, which may
  // differ from the request by a cent; kept. Today: P2PayPp.cpp:158.
  const boxpp::ServiceResult<std::int64_t> baseAmount = billing_.getExchange().toBase(*fromBaseToPsp.value, depositCurrency);
  if (!baseAmount.ok())
  {
    return conversionFailed(billing_, uuid, json, depositCurrency, *fromBaseToPsp.value, "to base currency funds: " + baseAmount.error->message());
  }

  const boxpp::ServiceResult<std::int64_t> baseFee = billing_.getExchange().toBase(fee, depositCurrency);
  if (!baseFee.ok())
  {
    return conversionFailed(billing_, uuid, json, depositCurrency, fee, "to base currency fee funds: " + baseFee.error->message());
  }

  const std::string sentJson     = getJson<P2PaySearchRequest, P2PaySearchRequestValidator>(*search.model);
  const std::string answeredJson = getJson<P2PaySearchRequestCreated, P2PaySearchRequestCreatedValidator>(created);

  const boxpp::ServiceResult<PaymentTransactionData> linked = billing_.getStorage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> depositRow = getDepositRow(tx, uuid);
      if (!depositRow.ok())
      {
        return depositRow;
      }

      const std::optional<billing_api::Cents> rowAmount    = payments::getCents(*baseAmount.value);
      const std::optional<billing_api::CentsOrZero> rowFee = payments::getCentsOrZero(*baseFee.value);
      if (!rowAmount || !rowFee)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          internal("P2Pay link amounts are out of range: " + std::to_string(*baseAmount.value) + ", fee " + std::to_string(*baseFee.value)));
      }

      NewPaymentTransactionData::Fields fields =
        payments::getNextRowFields(*depositRow.value, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);

      fields.currency_id = billing_.getExchange().getBaseCurrency();
      fields.amount      = *rowAmount;
      fields.fee         = *rowFee;
      fields.psp_id      = billing_api::PspId::P2Pay;
      // TODO(billing): an id that isn't a PspTxId (empty, past 255 characters) is not recorded, so no webhook
      // finds the payment; today an empty id was stored and matched an empty searchRequestId (bug 2).
      fields.psp_transaction_id                                 = payments::getPspTxId(created.id());
      fields.request_to_psp                                     = payments::getPayload(sentJson);
      fields.psp_response                                       = payments::getPayload(answeredJson);
      const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(fields);
      if (!row.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
      }

      return payments::record(tx, billing_.getSettings(), *row.value);
    });

  if (!linked.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*linked.error);
  }

  // TODO(billing): a widget URL that isn't a Url (no paymentUrl in the answer gives "&lang=…") is answered
  // without one; today the text was answered as it was. Today: P2PayPp.cpp:144, 156, 198.
  const boxpp::CreateResult<DepositStarted> started = DepositStartedValidator::create({
    .transaction_uuid = uuid,
    .url              = billing_api::Url::create(widgetUrl).value,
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
  const std::optional<P2PaySettings>& settings = billing_.getSettings().psps().p2pay();
  if (!settings)
  {
    return internal("P2Pay is not configured");
  }

  const boxpp::ServiceResult<P2PayDepositWebhook> webhook = getWebhook(request.body());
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
  const boxpp::ServiceResult<P2PayDepositWebhook> webhook = getWebhook(request.body());
  if (!webhook.ok())
  {
    return webhook.error;
  }

  const boxpp::ServiceResult<P2PayDepositWebhookData> signedData = getSignedData(*webhook.value);
  if (!signedData.ok())
  {
    return signedData.error;
  }

  const std::string searchRequestId               = signedData.value->searchRequestId().value_or("");
  const std::optional<billing_api::PspTxId> pspId = payments::getPspTxId(searchRequestId);
  if (!pspId)
  {
    return badRequest("failed to find transaction by uuid: " + searchRequestId);
  }

  return recordDepositCallback(billing_, *pspId, signedData.value->status().value_or(""), request.body());
}

} // namespace billing::psps::p2pay
