#include "billing/psps/kvitum/KvitumIntegration.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/money/Fees.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/psps/kvitum/KvitumAmounts.hpp"
#include "billing/psps/kvitum/KvitumConversionFailure.hpp"
#include "billing/psps/kvitum/KvitumCurrencies.hpp"
#include "billing/psps/kvitum/KvitumForm.hpp"
#include "billing/psps/kvitum/KvitumPaymentPage.hpp"
#include "billing/psps/kvitum/KvitumSignature.hpp"
#include "billing/psps/kvitum/KvitumWebhooks.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/storage/PspCatalog.hpp"
#include "billing/transport/FormModel.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/psps/KvitumDepositCallbackValidator.hpp"
#include "generated/cpp/models/psps/KvitumPaymentPageQueryValidator.hpp"
#include "generated/cpp/models/psps/KvitumSettings.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/types/Uuid.hpp>

namespace billing::psps::kvitum
{

namespace
{

/// What today's requestDeposit throws: the core records DepositLinkGenerationByPaymentProviderFailed with
/// the text and answers 500 DepositPreparationFailed (DepositAPI.cpp:512-538).
Outcome<DepositStarted> thrown(const std::string& text) noexcept
{
  return Outcome<DepositStarted>::fail(internal(billing_api::DepositErrorCode::DepositPreparationFailed, text));
}

/// Kvitum's catalog row, once its currencies are known to include UAH (today's getPspCurrencies
/// check, KvitumPp.cpp:260-271, then calculateFee's provider row).
Outcome<PspData> kvitumPsp(BillingTx& tx) noexcept
{
  const Outcome<std::vector<PspHintsData>> hints = storage::hintsOf(tx, billing_api::PspId::Kvitum);
  if (!hints.ok())
  {
    return Outcome<PspData>::fail(*hints.failure);
  }
  if (hints.value->empty())
  {
    // TODO(billing): today InternalErrorException(FundsInvalidCurrency), which the core turns into
    // DepositPreparationFailed like any throw; the code is lost there too. Today: KvitumPp.cpp:261-264.
    return Outcome<PspData>::fail(internal(billing_api::DepositErrorCode::DepositPreparationFailed, "failed to determine payment provider currencies"));
  }
  const bool takesUah = std::any_of(hints.value->begin(),
                                    hints.value->end(),
                                    [](const PspHintsData& row)
                                    {
                                      return row.currency_id() == billing_api::Currency::UAH;
                                    });
  if (!takesUah)
  {
    return Outcome<PspData>::fail(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "no payment provider currency match for player's deposit currency"));
  }
  const Outcome<std::optional<PspData>> row = storage::psp(tx, billing_api::PspId::Kvitum);
  if (!row.ok())
  {
    return Outcome<PspData>::fail(*row.failure);
  }
  if (!*row.value)
  {
    return Outcome<PspData>::fail(internal(billing_api::DepositErrorCode::DepositPreparationFailed, "no payment provider Kvitum"));
  }
  return Outcome<PspData>::of(**row.value);
}

/// The deposit's latest row, locked (the DepositRequestedByPlayer row the core committed).
Outcome<PaymentTransactionData> depositRow(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, uuid);
  if (!latest.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*latest.failure);
  }
  if (!*latest.value)
  {
    return Outcome<PaymentTransactionData>::fail(internal("no payment transaction " + uuid.value()));
  }
  return Outcome<PaymentTransactionData>::of(**latest.value);
}

/// A failed conversion (today's depositCurrencyConversionFail): its row, then Internal
/// DepositCurrencyConversionFailed (today's {"error": …} answer, a 500 at the core).
Outcome<DepositStarted> conversionFailed(Billing& billing,
                                         const boxpp::Uuid& uuid,
                                         const std::string& requestJson,
                                         billing_api::Currency currency,
                                         std::int64_t cents,
                                         const std::string& text) noexcept
{
  const Outcome<PaymentTransactionData> recorded = billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      const Outcome<PaymentTransactionData> previous = depositRow(tx, uuid);
      if (!previous.ok())
      {
        return previous;
      }
      return recordConversionFailure(tx, billing.settings(), *previous.value, currency, cents, requestJson, text);
    });
  if (!recorded.ok())
  {
    return Outcome<DepositStarted>::fail(*recorded.failure);
  }
  return Outcome<DepositStarted>::fail(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
}

} // namespace

KvitumIntegration::KvitumIntegration(Billing& billing) noexcept : billing_(billing)
{
}

billing_api::PspId KvitumIntegration::psp() const noexcept
{
  return billing_api::PspId::Kvitum;
}

Outcome<DepositStarted> KvitumIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<KvitumSettings>& settings = billing_.settings().psps().kvitum();
  if (!settings)
  {
    return thrown("Kvitum is not configured");
  }
  // TODO(billing): today BadRequestException(DepositEmptyXRealIp) thrown here, which the core records and
  // answers as 500 DepositPreparationFailed like any throw; kept. "Required" is today's ip_data.api_key !=
  // "INVALID_IP_DATA_API_KEY" (require_real_ip). The IP is not sent to Kvitum. Today: KvitumPp.cpp:216-219.
  if (!context.request().customer_ip() && billing_.settings().require_real_ip())
  {
    return thrown("X-Real-Ip is empty");
  }
  const Outcome<PspData> catalogRow = billing_.storage().read<PspData>(
    [](BillingTx& tx)
    {
      return kvitumPsp(tx);
    });
  if (!catalogRow.ok())
  {
    return thrown(catalogRow.failure->description());
  }

  const Funds& requested                      = context.request().funds();
  const std::int64_t requestedCents           = requested.amount().value();
  const boxpp::Uuid& uuid                     = context.transaction_uuid();
  const std::string requestJson               = jsonOf<DepositRequest, DepositRequestValidator>(context.request());
  const billing_api::Currency depositCurrency = billing_api::Currency::UAH; // today's hard-coded depositCurrency (KvitumPp.cpp:266-267)

  const Outcome<std::int64_t> converted = billing_.exchange().fromBaseToPsp(requestedCents, requested.currency_id(), depositCurrency);
  if (!converted.ok())
  {
    return conversionFailed(
      billing_, uuid, requestJson, requested.currency_id(), requestedCents, "to payment currency funds: " + converted.failure->description());
  }
  const std::int64_t fee    = money::pspFee(*catalogRow.value, *converted.value, true, true);
  const std::int64_t amount = pageAmount(*converted.value, fee);

  const std::optional<billing_api::KvitumCurrencyCode> currencyCode = kvitumCodeOf(depositCurrency);
  if (!currencyCode)
  {
    return thrown("Kvitum redirectUrl preparation error: No Kvitum code exists for this currency");
  }
  const std::optional<std::string> sign = pageSignature(amount, *currencyCode, settings->merchant_id(), uuid.value(), settings->secret_key());
  if (!sign)
  {
    return thrown("Kvitum redirectUrl preparation error: Failed to create request sign");
  }
  const boxpp::CreateResult<KvitumPaymentPageQuery> query = KvitumPaymentPageQueryValidator::create(KvitumPaymentPageQuery::Fields{
    .lang                  = pageLanguage(settings->deposit_page_languages(), context.profile().language()),
    .amount                = amount,
    .currency              = *currencyCode,
    .shop_id               = settings->merchant_id(),
    .sign                  = *sign,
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
  const std::string redirectUrl                  = pageUrl(settings->deposit_base_url(), *query.model);
  const boxpp::ValueResult<billing_api::Url> url = billing_api::Url::create(redirectUrl);
  if (!url.value)
  {
    // TODO(billing): today any text was answered as the URL; here one that isn't a Url (a setting with a
    // space, past 4096 characters) is refused before anything is recorded.
    return thrown("Kvitum redirectUrl preparation error: " + url.error.value_or(""));
  }

  // TODO(billing): the request is already in the base currency (anything else failed above), so this
  // "conversion" is the identity; kept as today. Today: KvitumPp.cpp:308-313.
  const Outcome<std::int64_t> baseAmount = billing_.exchange().toBase(requestedCents, requested.currency_id());
  if (!baseAmount.ok())
  {
    return conversionFailed(
      billing_, uuid, requestJson, requested.currency_id(), requestedCents, "to base currency funds: " + baseAmount.failure->description());
  }
  const Outcome<std::int64_t> baseFee = billing_.exchange().toBase(fee, depositCurrency);
  if (!baseFee.ok())
  {
    return conversionFailed(billing_, uuid, requestJson, depositCurrency, fee, "to base currency fee funds: " + baseFee.failure->description());
  }

  const Outcome<PaymentTransactionData> linked = billing_.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      const Outcome<PaymentTransactionData> previous = depositRow(tx, uuid);
      if (!previous.ok())
      {
        return previous;
      }
      const std::optional<billing_api::Cents> rowAmount    = payments::cents(*baseAmount.value);
      const std::optional<billing_api::CentsOrZero> rowFee = payments::centsOrZero(*baseFee.value);
      if (!rowAmount || !rowFee)
      {
        return Outcome<PaymentTransactionData>::fail(
          internal("Kvitum link amounts are out of range: " + std::to_string(*baseAmount.value) + ", fee " + std::to_string(*baseFee.value)));
      }
      NewPaymentTransactionData::Fields fields = payments::nextRowFields(*previous.value, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);
      fields.currency_id                       = billing_.exchange().baseCurrency();
      fields.amount                            = *rowAmount;
      fields.fee                               = *rowFee;
      fields.psp_id                            = billing_api::PspId::Kvitum;
      fields.request_to_psp                    = payments::payload(redirectUrl);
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
  const boxpp::CreateResult<DepositStarted> started = DepositStartedValidator::create(DepositStarted::Fields{
    .transaction_uuid = uuid,
    .url              = *url.value,
    .transaction_id   = std::nullopt,
  });
  if (!started.model)
  {
    return Outcome<DepositStarted>::fail(internal("DepositStarted: " + started.error.value_or("")));
  }
  return Outcome<DepositStarted>::of(*started.model);
}

std::optional<BillingFailure> KvitumIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<KvitumSettings>& settings = billing_.settings().psps().kvitum();
  if (!settings)
  {
    return internal("Kvitum is not configured");
  }
  const std::map<std::string, std::string> fields           = callbackFields(request.body());
  const boxpp::CreateResult<KvitumDepositCallback> callback = formModel<KvitumDepositCallback, KvitumDepositCallbackValidator>(fields);
  if (!callback.model)
  {
    return badRequest("failed to read the Kvitum callback: " + callback.error.value_or(""));
  }
  // TODO(billing): review — changed from today: the payment was looked up before the signature was
  // checked, so an unsigned callback learned whether a uuid exists (bug 8); here the signature comes first
  // (billing's webhook rule), so such a callback answers "Signature check failed" whatever its uuid.
  // Today: KvitumPp.cpp:58-65.
  if (!callbackSigned(fields, settings->secret_key(), billing_.settings().allow_test_mode()))
  {
    return badRequest("Signature check failed");
  }
  return std::nullopt;
}

std::optional<BillingFailure> KvitumIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const std::map<std::string, std::string> fields           = callbackFields(request.body());
  const boxpp::CreateResult<KvitumDepositCallback> callback = formModel<KvitumDepositCallback, KvitumDepositCallbackValidator>(fields);
  if (!callback.model)
  {
    return badRequest("failed to read the Kvitum callback: " + callback.error.value_or(""));
  }
  const std::string orderId             = callback.model->shop_order_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(orderId).value;
  if (!uuid)
  {
    return badRequest("No transaction found by uuid: " + orderId);
  }
  return recordDepositCallback(billing_, *callback.model, fields, *uuid);
}

} // namespace billing::psps::kvitum
