#include "psps/monofop/MonoFopIntegration.hpp"

#include "billing/payments/Recorder.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/psps/MonoFopCastaPayAnswerValidator.hpp"
#include "generated/cpp/models/psps/MonoFopCastaPayDepositValidator.hpp"
#include "generated/cpp/models/psps/MonoFopSettings.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Amounts.hpp"
#include "logic/money/Fees.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/monofop/MonoFopDestination.hpp"
#include "psps/monofop/MonoFopRows.hpp"
#include "psps/monofop/MonoFopSignature.hpp"
#include "psps/monofop/MonoFopWebhooks.hpp"
#include "psps/transport/FormEncoding.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/client/HttpClientResponse.hpp>
#include <boxpp/client/HttpTransport.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>

#include <string_view>

namespace billing::psps::monofop
{

namespace
{

// What today's provider threw: the core writes DepositLinkGenerationByPaymentProviderFailed with the text
// and answers 500 DepositPreparationFailed (DepositAPI.cpp:512-536).
boxpp::ServiceError preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

// The provider's currencies (its hints rows) must include the base currency the deposit is asked in
// (MonoFopPp.cpp:489-499). TODO(billing): today these throw InternalErrorException(FundsInvalidCurrency),
// which the generic catch answers as DepositPreparationFailed; kept.
std::optional<boxpp::ServiceError> baseCurrencyOffered(const BillingService& billing, billing_api::Currency base) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = billing.getStorage().getHintsOf(billing_api::PspId::MonoFop);
  if (!hintsOf.ok())
  {
    return preparationFailed(boxpp::errorOf(hintsOf).message());
  }

  if (hintsOf.value->empty())
  {
    return preparationFailed("failed to determine payment provider currencies");
  }

  const bool offered = std::any_of(hintsOf.value->begin(),
                                   hintsOf.value->end(),
                                   [base](const PspHintsData& row)
                                   {
                                     return row.currency_id() == base;
                                   });

  return offered ? std::nullopt : std::optional<boxpp::ServiceError>(preparationFailed("no payment provider currency match for player's deposit currency"));
}

// The deposit's DepositRequestedByPlayer row, which the core committed.
boxpp::ServiceResult<PaymentTransactionData> getRequestedRow(BillingTx& tx, const DepositContext& context) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> rowById = tx.getRowById(context.requested_row_id());
  if (!rowById.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(rowById));
  }

  if (!*rowById.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      internal("MonoFop: no DepositRequestedByPlayer row " + std::to_string(context.requested_row_id().value())));
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(**rowById.value);
}

// A conversion failure: its row in its own transaction, then the boxpp::ServiceError today's {"error": {16, …}} answer
// became (a 500 from the core, DepositAPI.cpp:188-200).
boxpp::ServiceError conversionFailed(const BillingService& billing,
                                     const DepositContext& context,
                                     billing_api::MoneyType moneyType,
                                     billing_api::Currency currency,
                                     std::int64_t cents,
                                     const std::string& errorText) noexcept
{
  const boxpp::ServiceResult<PaymentTransactionData> written = billing.getStorage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> requestedRow = getRequestedRow(tx, context);
      if (!requestedRow.ok())
      {
        return requestedRow;
      }

      // The player's request, as the core kept it on the first row (today's body.dump()).
      const std::optional<billing_api::PspPayload>& request = requestedRow.value->request_to_psp();
      return recordConversionFailure(tx,
                                     billing.getSettings(),
                                     *requestedRow.value,
                                     moneyType,
                                     currency,
                                     cents,
                                     request ? std::optional<std::string>(request->value()) : std::nullopt,
                                     errorText);
    });

  return written.ok() ? internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText) : *written.error;
}

// The form CastaPay takes, keys in alphabetical order as today's std::map sends them.
std::map<std::string, std::string> getCastaPayFields(const MonoFopCastaPayDeposit& form) noexcept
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
boxpp::ServiceResult<boxpp::HttpClientResponse> postToCastaPay(const BillingService& billing, const MonoFopSettings& settings, const std::string& form) noexcept
{
  const std::shared_ptr<boxpp::HttpTransport>& transport = billing.clientTransport();
  if (!transport)
  {
    return boxpp::ServiceResult<boxpp::HttpClientResponse>::ofError(preparationFailed("MonoFop: no HTTP transport"));
  }

  const boxpp::HttpClientResponse response = transport->post(
    std::string(settings.deposit_api_address().value()), form, "application/x-www-form-urlencoded", std::map<std::string, std::string>{}, settings.timeout());

  if (response.statusCode != 200)
  {
    return boxpp::ServiceResult<boxpp::HttpClientResponse>::ofError(
      preparationFailed("error while creating MonoFop non-direct deposit URL: HTTP " + std::to_string(response.statusCode)));
  }

  return boxpp::ServiceResult<boxpp::HttpClientResponse>::of(response);
}

// The payment page in CastaPay's answer (MonoFopPp.cpp:552-561).
boxpp::ServiceResult<billing_api::Url> getPaymentPage(const boxpp::HttpClientResponse& response) noexcept
{
  const boxpp::CreateResult<MonoFopCastaPayAnswer> modelOfJson = getModelOfJson<MonoFopCastaPayAnswer, MonoFopCastaPayAnswerValidator>(response.body);
  if (!modelOfJson.model)
  {
    return boxpp::ServiceResult<billing_api::Url>::ofError(
      preparationFailed("error while creating MonoFop non-direct deposit URL: " + modelOfJson.error.value_or("not an answer")));
  }

  if (!modelOfJson.model->status())
  {
    // TODO(billing): today the error body is read a second time, so it is empty in the log (bug #13); here
    // it isn't logged either.
    return boxpp::ServiceResult<billing_api::Url>::ofError(preparationFailed("error while creating MonoFop non-direct deposit URL: status is not true"));
  }

  if (!modelOfJson.model->data())
  {
    return boxpp::ServiceResult<billing_api::Url>::ofError(preparationFailed("error while creating MonoFop non-direct deposit URL: no data"));
  }

  // TODO(billing): today any text in `data` is sent to the player; here it must be an http(s) URL.
  const std::optional<billing_api::Url> page = billing_api::Url::create(*modelOfJson.model->data()).value;
  if (!page)
  {
    return boxpp::ServiceResult<billing_api::Url>::ofError(preparationFailed("error while creating MonoFop non-direct deposit URL: data is not a URL"));
  }

  return boxpp::ServiceResult<billing_api::Url>::of(*page);
}

} // namespace

MonoFopIntegration::MonoFopIntegration(BillingService& billing) noexcept : billing_(billing)
{
}

billing_api::PspId MonoFopIntegration::getPsp() const noexcept
{
  return billing_api::PspId::MonoFop;
}

boxpp::ServiceResult<DepositStarted> MonoFopIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<MonoFopSettings>& settings = billing_.getSettings().psps().mono_fop();
  if (!settings)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("MonoFop is not configured"));
  }

  if (!context.request().customer_ip() && billing_.getSettings().require_real_ip())
  {
    // TODO(billing): today a BadRequestException(DepositEmptyXRealIp) thrown inside the provider, which the
    // generic catch turns into a 500 DepositPreparationFailed; kept. The IP is not sent. Today: MonoFopPp.cpp:445-448.
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("X-Real-Ip is empty"));
  }

  const billing_api::Currency baseCurrency = billing_.getExchange().getBaseCurrency();
  if (const std::optional<boxpp::ServiceError> notOffered = baseCurrencyOffered(billing_, baseCurrency))
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*notOffered);
  }

  const Funds& requested = context.request().funds();

  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp =
    billing_.getExchange().getFromBaseToPsp(requested.amount().value(), requested.currency_id(), baseCurrency);

  if (!fromBaseToPsp.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(conversionFailed(billing_,
                                                                          context,
                                                                          requested.money_type_id(),
                                                                          requested.currency_id(),
                                                                          requested.amount().value(),
                                                                          "to payment currency funds: " + fromBaseToPsp.error->message()));
  }

  const boxpp::StorageResult<std::optional<PspData>> pspRow = billing_.getStorage().getPsp(billing_api::PspId::MonoFop);
  if (!pspRow.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed(boxpp::errorOf(pspRow).message()));
  }

  if (!*pspRow.value)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("no psp row for MonoFop"));
  }

  // The fee is the payer's: grossed up and added to what CastaPay charges, never taken from the credit
  // (MonoFopPp.cpp:508-510). 1000 cents at 0.02 → 21 → "10.21". Today "%.2f" of converted/100 + fee/100.
  const std::int64_t fee = money::getPspFee(**pspRow.value, *fromBaseToPsp.value, true, true);
  if (!context.profile().email())
  {
    // TODO(billing): today DepositInsufficientData, thrown inside the provider, reaches the player as a generic
    // 500 DepositPreparationFailed (bug #17); kept. Today: MonoFopPp.cpp:512-517.
    return boxpp::ServiceResult<DepositStarted>::ofError(
      preparationFailed("failed to generate deposit link since no email found for playerId " + std::to_string(context.profile().player_id().value())));
  }

  const boxpp::CreateResult<MonoFopCastaPayDeposit> form = MonoFopCastaPayDepositValidator::create({
    .amount       = money::getDecimalText(*fromBaseToPsp.value + fee),
    .email        = std::string(context.profile().email()->value()),
    .order_id     = context.transaction_uuid(),
    .redirect_url = std::string(settings->result_url().value()) + context.transaction_uuid().value(),
    .webhook_url  = std::string(settings->deposit_webhook_url().value()),
  });

  if (!form.model)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("MonoFop deposit form: " + form.error.value_or("refused")));
  }

  // Values percent-encoded as cpprest's encode_data_string does (RFC 3986 unreserved kept).
  const std::string encoded                                      = encodeForm(getCastaPayFields(*form.model));
  const boxpp::ServiceResult<boxpp::HttpClientResponse> answered = postToCastaPay(billing_, *settings, encoded);
  if (!answered.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*answered.error);
  }

  const boxpp::ServiceResult<billing_api::Url> paymentPage = getPaymentPage(*answered.value);
  if (!paymentPage.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*paymentPage.error);
  }

  const boxpp::ServiceResult<std::int64_t> baseAmount = billing_.getExchange().toBase(*fromBaseToPsp.value, baseCurrency);
  if (!baseAmount.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(conversionFailed(
      billing_, context, requested.money_type_id(), baseCurrency, *fromBaseToPsp.value, "to base currency funds: " + baseAmount.error->message()));
  }

  const boxpp::ServiceResult<std::int64_t> baseFee = billing_.getExchange().toBase(fee, baseCurrency);
  if (!baseFee.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      conversionFailed(billing_, context, requested.money_type_id(), baseCurrency, fee, "to base currency fee funds: " + baseFee.error->message()));
  }

  const std::optional<billing_api::Cents> linkAmount    = payments::getCents(*baseAmount.value);
  const std::optional<billing_api::CentsOrZero> linkFee = payments::getCentsOrZero(*baseFee.value);
  if (!linkAmount || !linkFee)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("MonoFop: a converted amount or fee breaks its type"));
  }

  const std::string& answerText = answered.value->body;

  const boxpp::ServiceResult<PaymentTransactionData> linked = billing_.getStorage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> requestedRow = getRequestedRow(tx, context);
      if (!requestedRow.ok())
      {
        return requestedRow;
      }

      // The row being built: the request's fields with the link's. No provider id: Monobank's invoice id
      // comes with the first webhook.
      NewPaymentTransactionData::Fields fields =
        payments::getNextRowFields(*requestedRow.value, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);

      fields.currency_id    = baseCurrency;
      fields.amount         = *linkAmount;
      fields.fee            = *linkFee;
      fields.request_to_psp = payments::getPayload(encoded);
      // Today CastaPay's JSON parsed and serialised again; here as received.
      fields.psp_response                                       = payments::getPayload(answerText);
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

  return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                .transaction_uuid = context.transaction_uuid(),
                                                                .url              = *paymentPage.value,
                                                                .transaction_id   = std::nullopt,
                                                              }),
                                                              "DepositStarted"));
}

std::optional<boxpp::ServiceError> MonoFopIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<MonoFopSettings>& settings = billing_.getSettings().psps().mono_fop();
  if (!settings)
  {
    return internal("MonoFop is not configured");
  }

  // TODO(billing): review — changed from today: the signature is checked first, before the body is read and
  // the deposit looked up; today the uuid lookup came first, so an unsigned request learned whether a uuid
  // exists (bug #7). What passes is the same. Today: MonoFopPp.cpp:72-109.
  const std::optional<std::string_view> sign = request.header("x-sign");
  if (!sign)
  {
    return badRequest("Invalid header provided, no 'X-Sign' is found");
  }

  const boxpp::ServiceResult<std::string> publicKey = getPublicKey(billing_, *settings);
  if (!publicKey.ok())
  {
    return *publicKey.error;
  }

  // TODO(billing): review — changed from today: X-Sign is verified over the body as received; today over the
  // body parsed and serialised again (insertion order kept, nlohmann's escaping), so a webhook whose bytes
  // differ from that (escaped Cyrillic in `destination`, "\/", spacing, number formats) failed with 400
  // although Monobank signed it (bug #1). Today: MonoFopPp.cpp:613-618.
  if (!verifySignature(*sign, *publicKey.value, request.body()))
  {
    return badRequest("Signature check failed");
  }

  return std::nullopt;
}

std::optional<boxpp::ServiceError> MonoFopIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::ServiceResult<MonoFopInvoiceWebhook> invoice = getInvoice(request.body());
  if (!invoice.ok())
  {
    return invoice.error;
  }

  const std::string transactionUuidText       = getTransactionUuidText(invoice.value->destination().value_or(""));
  const std::optional<boxpp::Uuid> parsedUuid = boxpp::Uuid::create(transactionUuidText).value;
  if (!parsedUuid)
  {
    return badRequest("No transaction found by uuid: " + transactionUuidText);
  }

  const boxpp::Uuid transactionUuid = *parsedUuid;

  // TODO(billing): the uuid is looked up without the provider (bug #7): a signed webhook whose destination
  // names another provider's deposit acts on it; kept. Today: MonoFopPp.cpp:72-97.
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> requested =
    billing_.getStorage().getFirstRowOfType(transactionUuid, billing_api::TransactionType::DepositRequestedByPlayer);

  if (!requested.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(requested));
  }

  if (!*requested.value)
  {
    return badRequest("No transaction found by uuid: " + transactionUuidText);
  }

  return recordDepositCallback(billing_, transactionUuid, (*requested.value)->amount().value(), *invoice.value, request.body());
}

} // namespace billing::psps::monofop
