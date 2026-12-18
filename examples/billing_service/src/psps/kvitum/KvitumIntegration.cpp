#include "psps/kvitum/KvitumIntegration.hpp"

#include "billing/payments/Recorder.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/psps/KvitumDepositCallbackValidator.hpp"
#include "generated/cpp/models/psps/KvitumPaymentPageQueryValidator.hpp"
#include "generated/cpp/models/psps/KvitumSettings.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Fees.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/kvitum/KvitumAmounts.hpp"
#include "psps/kvitum/KvitumConversionFailure.hpp"
#include "psps/kvitum/KvitumCurrencies.hpp"
#include "psps/kvitum/KvitumForm.hpp"
#include "psps/kvitum/KvitumPaymentPage.hpp"
#include "psps/kvitum/KvitumSignature.hpp"
#include "psps/kvitum/KvitumWebhooks.hpp"
#include "psps/transport/FormModel.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>

namespace billing::psps::kvitum
{

namespace
{

/// What today's requestDeposit throws: the core records DepositLinkGenerationByPaymentProviderFailed with
/// the text and answers 500 DepositPreparationFailed (DepositAPI.cpp:512-538).
boxpp::ServiceResult<DepositStarted> thrown(const std::string& text) noexcept
{
  return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositPreparationFailed, text));
}

/// Kvitum's catalog row, once its currencies are known to include UAH (today's getPspCurrencies
/// check, KvitumPp.cpp:260-271, then calculateFee's provider row).
boxpp::ServiceResult<PspData> getKvitumPsp(BillingTx& tx) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = tx.getHintsOf(billing_api::PspId::Kvitum);
  if (!hintsOf.ok())
  {
    return boxpp::ServiceResult<PspData>::ofError(boxpp::errorOf(hintsOf));
  }

  if (hintsOf.value->empty())
  {
    // TODO(billing): today InternalErrorException(FundsInvalidCurrency), which the core turns into
    // DepositPreparationFailed like any throw; the code is lost there too. Today: KvitumPp.cpp:261-264.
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

  const boxpp::StorageResult<std::optional<PspData>> psp = tx.getPsp(billing_api::PspId::Kvitum);
  if (!psp.ok())
  {
    return boxpp::ServiceResult<PspData>::ofError(boxpp::errorOf(psp));
  }

  if (!*psp.value)
  {
    return boxpp::ServiceResult<PspData>::ofError(internal(billing_api::DepositErrorCode::DepositPreparationFailed, "no payment provider Kvitum"));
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

KvitumIntegration::KvitumIntegration(BillingService& billing) noexcept : billing_(billing)
{
}

billing_api::PspId KvitumIntegration::getPsp() const noexcept
{
  return billing_api::PspId::Kvitum;
}

boxpp::ServiceResult<DepositStarted> KvitumIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<KvitumSettings>& settings = billing_.getSettings().psps().kvitum();
  if (!settings)
  {
    return thrown("Kvitum is not configured");
  }

  // TODO(billing): today BadRequestException(DepositEmptyXRealIp) thrown here, which the core records and
  // answers as 500 DepositPreparationFailed like any throw; kept. "Required" is today's ip_data.api_key !=
  // "INVALID_IP_DATA_API_KEY" (require_real_ip). The IP is not sent to Kvitum. Today: KvitumPp.cpp:216-219.
  if (!context.request().customer_ip() && billing_.getSettings().require_real_ip())
  {
    return thrown("X-Real-Ip is empty");
  }

  const boxpp::ServiceResult<PspData> catalogRow = billing_.getStorage().read<PspData>(
    [](BillingTx& tx)
    {
      return getKvitumPsp(tx);
    });

  if (!catalogRow.ok())
  {
    return thrown(catalogRow.error->message());
  }

  const Funds& requested                      = context.request().funds();
  const std::int64_t requestedCents           = requested.amount().value();
  const boxpp::Uuid& uuid                     = context.transaction_uuid();
  const std::string json                      = getJson<DepositRequest, DepositRequestValidator>(context.request());
  const billing_api::Currency depositCurrency = billing_api::Currency::UAH; // today's hard-coded depositCurrency (KvitumPp.cpp:266-267)

  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp = billing_.getExchange().getFromBaseToPsp(requestedCents, requested.currency_id(), depositCurrency);
  if (!fromBaseToPsp.ok())
  {
    return conversionFailed(billing_, uuid, json, requested.currency_id(), requestedCents, "to payment currency funds: " + fromBaseToPsp.error->message());
  }

  const std::int64_t fee        = money::getPspFee(*catalogRow.value, *fromBaseToPsp.value, true, true);
  const std::int64_t pageAmount = getPageAmount(*fromBaseToPsp.value, fee);

  const std::optional<billing_api::KvitumCurrencyCode> kvitumCode = getKvitumCode(depositCurrency);
  if (!kvitumCode)
  {
    return thrown("Kvitum redirectUrl preparation error: No Kvitum code exists for this currency");
  }

  const std::optional<std::string> pageSignature = getPageSignature(pageAmount, *kvitumCode, settings->merchant_id(), uuid.value(), settings->secret_key());
  if (!pageSignature)
  {
    return thrown("Kvitum redirectUrl preparation error: Failed to create request sign");
  }

  const boxpp::CreateResult<KvitumPaymentPageQuery> query = KvitumPaymentPageQueryValidator::create({
    .lang                  = getPageLanguage(settings->deposit_page_languages(), context.profile().language()),
    .amount                = pageAmount,
    .currency              = *kvitumCode,
    .shop_id               = settings->merchant_id(),
    .sign                  = *pageSignature,
    .shop_order_id         = uuid,
    .failed_url            = settings->fail_url(),
    .success_url           = settings->success_url(),
    .customer_id           = context.profile().player_id(),
    .callback_url          = settings->deposit_webhook_url(),
    .callback_rejected_url = settings->deposit_webhook_url(),
  });

  if (!query.model)
  {
    return thrown("Kvitum redirectUrl preparation error: " + query.error.value_or(""));
  }

  const std::string pageUrl                      = getPageUrl(settings->deposit_base_url(), *query.model);
  const boxpp::ValueResult<billing_api::Url> url = billing_api::Url::create(pageUrl);
  if (!url.value)
  {
    // TODO(billing): today any text was answered as the URL; here one that isn't a Url (a setting with a
    // space, past 4096 characters) is refused before anything is recorded.
    return thrown("Kvitum redirectUrl preparation error: " + url.error.value_or(""));
  }

  // TODO(billing): the request is already in the base currency (anything else failed above), so this
  // "conversion" is the identity; kept as today. Today: KvitumPp.cpp:308-313.
  const boxpp::ServiceResult<std::int64_t> baseAmount = billing_.getExchange().toBase(requestedCents, requested.currency_id());
  if (!baseAmount.ok())
  {
    return conversionFailed(billing_, uuid, json, requested.currency_id(), requestedCents, "to base currency funds: " + baseAmount.error->message());
  }

  const boxpp::ServiceResult<std::int64_t> baseFee = billing_.getExchange().toBase(fee, depositCurrency);
  if (!baseFee.ok())
  {
    return conversionFailed(billing_, uuid, json, depositCurrency, fee, "to base currency fee funds: " + baseFee.error->message());
  }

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
          internal("Kvitum link amounts are out of range: " + std::to_string(*baseAmount.value) + ", fee " + std::to_string(*baseFee.value)));
      }

      NewPaymentTransactionData::Fields fields =
        payments::getNextRowFields(*depositRow.value, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);

      fields.currency_id                                        = billing_.getExchange().getBaseCurrency();
      fields.amount                                             = *rowAmount;
      fields.fee                                                = *rowFee;
      fields.psp_id                                             = billing_api::PspId::Kvitum;
      fields.request_to_psp                                     = payments::getPayload(pageUrl);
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

  const boxpp::CreateResult<DepositStarted> started = DepositStartedValidator::create({
    .transaction_uuid = uuid,
    .url              = *url.value,
    .transaction_id   = std::nullopt,
  });

  if (!started.model)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal("DepositStarted: " + started.error.value_or("")));
  }

  return boxpp::ServiceResult<DepositStarted>::of(*started.model);
}

std::optional<boxpp::ServiceError> KvitumIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<KvitumSettings>& settings = billing_.getSettings().psps().kvitum();
  if (!settings)
  {
    return internal("Kvitum is not configured");
  }

  const std::map<std::string, std::string> callbackFields    = getCallbackFields(request.body());
  const boxpp::CreateResult<KvitumDepositCallback> formModel = getFormModel<KvitumDepositCallback, KvitumDepositCallbackValidator>(callbackFields);
  if (!formModel.model)
  {
    return badRequest("failed to read the Kvitum callback: " + formModel.error.value_or(""));
  }

  // TODO(billing): review — changed from today: the payment was looked up before the signature was
  // checked, so an unsigned callback learned whether a uuid exists (bug 8); here the signature comes first
  // (billing's webhook rule), so such a callback answers "Signature check failed" whatever its uuid.
  // Today: KvitumPp.cpp:58-65.
  if (!callbackSigned(callbackFields, settings->secret_key(), billing_.getSettings().allow_test_mode()))
  {
    return badRequest("Signature check failed");
  }

  return std::nullopt;
}

std::optional<boxpp::ServiceError> KvitumIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const std::map<std::string, std::string> callbackFields    = getCallbackFields(request.body());
  const boxpp::CreateResult<KvitumDepositCallback> formModel = getFormModel<KvitumDepositCallback, KvitumDepositCallbackValidator>(callbackFields);
  if (!formModel.model)
  {
    return badRequest("failed to read the Kvitum callback: " + formModel.error.value_or(""));
  }

  const std::string orderId             = formModel.model->shop_order_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(orderId).value;
  if (!uuid)
  {
    return badRequest("No transaction found by uuid: " + orderId);
  }

  return recordDepositCallback(billing_, *formModel.model, callbackFields, *uuid);
}

} // namespace billing::psps::kvitum
