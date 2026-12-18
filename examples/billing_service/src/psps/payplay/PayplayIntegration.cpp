#include "psps/payplay/PayplayIntegration.hpp"

#include "billing/payments/Recorder.hpp"
#include "generated/cpp/clients/PayplayApiApiClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/PayplayNetworkConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/psps/PayplayPayoutCreatedValidator.hpp"
#include "generated/cpp/models/psps/PayplayPayoutRequestValidator.hpp"
#include "generated/cpp/models/psps/PayplaySettings.hpp"
#include "generated/cpp/models/psps/PayplayTopupCreatedValidator.hpp"
#include "generated/cpp/models/psps/PayplayTopupRequestValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/crypto/Hashing.hpp"
#include "logic/money/Amounts.hpp"
#include "logic/money/Fees.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/payplay/PayplayErrorJson.hpp"
#include "psps/payplay/PayplaySignature.hpp"
#include "psps/payplay/PayplayWebhooks.hpp"
#include "psps/transport/HeaderTransport.hpp"
#include "psps/transport/PspClientSettings.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/client/HttpTransport.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

#include <string_view>

namespace billing::psps::payplay
{

namespace
{

/// What each callback says without a `transaction`.
constexpr std::string_view depositMissingText    = "missing 'transaction' body wrapped";
constexpr std::string_view withdrawalMissingText = "missing 'transaction'";

constexpr billing_api::PspId payplay                      = billing_api::PspId::Payplay;
constexpr billing_api::DepositErrorCode preparationFailed = billing_api::DepositErrorCode::DepositPreparationFailed;

std::shared_ptr<billing_api::PayplayApiApiClient> getClient(const BillingService& billing) noexcept
{
  const std::optional<PayplaySettings>& settings = billing.getSettings().psps().payplay();
  if (!settings)
  {
    return nullptr;
  }

  const auto authenticated = std::make_shared<HeaderTransport>(billing.clientTransport(),
                                                               std::map<std::string, std::string>{
                                                                 {"authorization", "Bearer " + settings->api_key()},
                                                               });

  // Today's timeout is cpprest's default, 30 s; no retries, as today.
  return std::make_shared<billing_api::PayplayApiApiClient>(authenticated, getPspClientSettings(settings->base_url(), std::chrono::milliseconds(30000)));
}

/// Today's provider-currency check (getPspCurrencies, ExchangeCalculator.cpp:201-213): the
/// provider's hints rows must include `currency`. The text of the refusal, or std::nullopt.
std::optional<std::string> getCurrencyRefusal(const std::vector<PspHintsData>& hints, billing_api::Currency currency, const std::string& direction) noexcept
{
  if (hints.empty())
  {
    return std::string("failed to determine payment provider currencies");
  }

  for (const PspHintsData& row : hints)
  {
    if (row.currency_id() == currency)
    {
      return std::nullopt;
    }
  }

  return "no payment provider currency match for player's " + direction + " currency";
}

/// One row of the deposit, after its DepositRequestedByPlayer row: today's TransactionParams{type, fee,
/// {}, Payplay, {}, uuid, externalId, request, response} with `amount` in `currency`.
boxpp::ServiceResult<NewPaymentTransactionData> getDepositRow(const DepositContext& context,
                                                              billing_api::TransactionType type,
                                                              billing_api::Currency currency,
                                                              std::int64_t amount,
                                                              std::int64_t fee,
                                                              const std::string& externalId,
                                                              const std::string& request,
                                                              const std::string& response) noexcept
{
  const std::optional<billing_api::Cents> rowAmount    = payments::getCents(amount);
  const std::optional<billing_api::CentsOrZero> rowFee = payments::getCentsOrZero(fee);
  const std::optional<billing_api::CentsOrZero> noTax  = payments::getCentsOrZero(0);
  if (!rowAmount || !rowFee || !noTax)
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(internal("Payplay deposit row: amount or fee out of range"));
  }

  return payments::getNewRow(NewPaymentTransactionData::Fields{
    .uuid                     = context.transaction_uuid(),
    .player_id                = context.profile().player_id(),
    .type_id                  = type,
    .money_type_id            = context.request().funds().money_type_id(),
    .currency_id              = currency,
    .amount                   = *rowAmount,
    .fee                      = *rowFee,
    .country_tax              = *noTax,
    .resolution_id            = std::nullopt,
    .psp_id                   = payplay,
    .player_payment_method_id = std::nullopt,
    .psp_transaction_id       = payments::getPspTxId(externalId),
    .request_to_psp           = payments::getPayload(request),
    .psp_response             = payments::getPayload(response),
    .commentary               = std::nullopt,
  });
}

/// Appends one row in its own transaction (today's TransactionGuard around updateBalance).
std::optional<boxpp::ServiceError> recordAlone(BillingService& billing, const boxpp::ServiceResult<NewPaymentTransactionData>& row) noexcept
{
  if (!row.ok())
  {
    return row.error;
  }

  return billing.getStorage().writeStatus(
    [&](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      return payments::record(tx, billing.getSettings(), *row.value).error;
    });
}

/// Today's depositCurrencyConversionFail and the throw after it (PayplayPp.cpp:87-121, 133-160): a
/// DepositCurrencyConversionFailed row of `funds` in `currency`, then an exception the core turns into
/// its own DepositLinkGenerationByPaymentProviderFailed row and a 500.
/// TODO(billing): one failed conversion leaves two failure rows, kept (the core writes the second on
/// internal(DepositPreparationFailed)). Today: PayplayPp.cpp:133-160, DepositAPI.cpp:512-538.
boxpp::ServiceResult<DepositStarted> conversionFailed(
  BillingService& billing, const DepositContext& context, billing_api::Currency currency, std::int64_t funds, const std::string& errorText) noexcept
{
  const std::optional<boxpp::ServiceError> recorded = recordAlone(billing,
                                                                  getDepositRow(context,
                                                                                billing_api::TransactionType::DepositCurrencyConversionFailed,
                                                                                currency,
                                                                                funds,
                                                                                0,
                                                                                "",
                                                                                getJson<DepositRequest, DepositRequestValidator>(context.request()),
                                                                                errorText));

  if (recorded)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*recorded);
  }

  const std::string errorJson = getErrorJson(billing_api::toInt(billing_api::DepositErrorCode::DepositCurrencyConversionFailed), errorText);
  return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, errorJson));
}

/// The callback's body as today's OrderedBodyValidator parses it (keys in the order received,
/// AccountAPI.cpp:534-555), with its `transaction` (PayplayPp.cpp:256-261, 458-463). `missingText` is what
/// each callback says without a `transaction`.
boxpp::ServiceResult<nlohmann::ordered_json> getCallback(const boxpp::HttpRequest& request, std::string_view missingText) noexcept
{
  const nlohmann::ordered_json body = nlohmann::ordered_json::parse(request.body(), nullptr, false);
  if (body.is_discarded())
  {
    return boxpp::ServiceResult<nlohmann::ordered_json>::ofError(badRequest("body is not a valid json: " + request.body()));
  }

  if (!body.contains("transaction"))
  {
    return boxpp::ServiceResult<nlohmann::ordered_json>::ofError(badRequest(std::string(missingText)));
  }

  return boxpp::ServiceResult<nlohmann::ordered_json>::of(body);
}

/// The callback's signature checked with `key` (PayplayPp.cpp:256-271, 458-473), after its body
/// (getCallback).
std::optional<boxpp::ServiceError> getSignatureRefusal(const boxpp::HttpRequest& request, const std::string& key, std::string_view missingText) noexcept
{
  const boxpp::ServiceResult<nlohmann::ordered_json> callback = getCallback(request, missingText);
  if (!callback.ok())
  {
    return callback.error;
  }

  const std::optional<std::string_view> signature = request.header("signature");
  if (!signature)
  {
    return badRequest("could not extract 'Signature'");
  }

  const std::optional<std::string> callbackSignature = getCallbackSignature(*callback.value, key);
  if (!callbackSignature)
  {
    return internal("could not compute Payplay's signature");
  }

  // TODO(billing): today's comparison is `==` (bug 7); this one takes constant time, same verdicts.
  if (!crypto::sameSignature(*signature, *callbackSignature))
  {
    return badRequest("failed signature check");
  }

  return std::nullopt;
}

} // namespace

PayplayIntegration::PayplayIntegration(BillingService& billing) noexcept : billing_(billing), api_(getClient(billing))
{
}

billing_api::PspId PayplayIntegration::getPsp() const noexcept
{
  return payplay;
}

boxpp::ServiceResult<DepositStarted> PayplayIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<PayplaySettings>& settings = billing_.getSettings().psps().payplay();
  if (!settings || !api_)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "Payplay has no settings (psps.payplay)"));
  }

  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = billing_.getStorage().getHintsOf(payplay);
  if (!hintsOf.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(boxpp::errorOf(hintsOf));
  }

  // The top-up is priced in USD, hard-coded ("TODO: improve this?"). Today: PayplayPp.cpp:131.
  if (const std::optional<std::string> currencyRefusal = getCurrencyRefusal(*hintsOf.value, billing_api::Currency::USD, "deposit"))
  {
    // TODO(billing): review — changed from today: InternalErrorException(code, text, {}) throws while it
    // builds its JSON (`{}` is null), so the core's failure row carries nlohmann's error instead of this
    // text; here the text the code meant. Still the core's row and a 500. Today: PayplayPp.cpp:124-135.
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, *currencyRefusal));
  }

  const boxpp::StorageResult<std::optional<PspData>> pspRow = billing_.getStorage().getPsp(payplay);
  if (!pspRow.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(boxpp::errorOf(pspRow));
  }

  if (!*pspRow.value)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "no psp row for Payplay"));
  }

  const DepositRequest& request                          = context.request();
  const Funds& funds                                     = request.funds();
  const std::int64_t requested                           = funds.amount().value();
  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp = billing_.getExchange().getFromBaseToPsp(requested, funds.currency_id(), billing_api::Currency::USD);
  if (!fromBaseToPsp.ok())
  {
    return conversionFailed(billing_, context, funds.currency_id(), requested, "to payment currency funds: " + fromBaseToPsp.error->message());
  }

  // The fee grosses the USD amount up (deposit_fee_ratio 0.009), rounded up; the fixed fee is skipped for
  // Payplay (money::getPspFee, today's BasePp.cpp:73-78).
  const std::int64_t feeUsd                          = money::getPspFee(**pspRow.value, *fromBaseToPsp.value, true, true);
  const std::int64_t totalUsd                        = *fromBaseToPsp.value + feeUsd;
  const boxpp::ServiceResult<std::int64_t> baseFunds = billing_.getExchange().toBase(requested, funds.currency_id());
  if (!baseFunds.ok())
  {
    return conversionFailed(billing_, context, funds.currency_id(), requested, "to base currency funds: " + baseFunds.error->message());
  }

  const boxpp::ServiceResult<std::int64_t> baseFee = billing_.getExchange().toBase(feeUsd, billing_api::Currency::USD);
  if (!baseFee.ok())
  {
    return conversionFailed(billing_, context, billing_api::Currency::USD, feeUsd, "to base currency fee funds: " + baseFee.error->message());
  }

  const std::string uuidText = context.transaction_uuid().toString();

  const boxpp::CreateResult<PayplayTopupRequest> body = PayplayTopupRequestValidator::create({
    .amount            = money::getDecimalText(totalUsd),
    .currency          = billing_api::toStringStd(billing_api::Currency::USD),
    .external_order_id = uuidText,
    // TODO(billing): the success and the failure page are the same URL; kept. Today: PayplayPp.cpp:833-834.
    .failure_link    = settings->result_url() + uuidText,
    .successful_link = settings->result_url() + uuidText,
  });

  if (!body.model)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "Payplay top-up request: " + body.error.value_or("")));
  }

  const std::string json                                = getJson<PayplayTopupRequest, PayplayTopupRequestValidator>(*body.model);
  const boxpp::ClientResult<PayplayTopupCreated> answer = api_->createCryptoTopup(body.model->fields(), {.slug = settings->slug()});
  if (!answer.ok() || !answer.data)
  {
    // Today's depositCreationFail (PayplayPp.cpp:162-198, 205-215): its own failure row, then an error the
    // core answers as a generic 500 (the code dropped). internal() without a code: the core passes it on.
    // TODO(boxpp): today's row keeps Payplay's answer to a failed call; a ClientResult keeps only boxpp's
    // error text. Today: PayplayPp.cpp:844-856.
    const std::string error = answer.error.value_or("no answer");

    const std::optional<boxpp::ServiceError> recorded = recordAlone(billing_,
                                                                    getDepositRow(context,
                                                                                  billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
                                                                                  billing_.getExchange().getBaseCurrency(),
                                                                                  *baseFunds.value,
                                                                                  *baseFee.value,
                                                                                  "",
                                                                                  json,
                                                                                  error));

    if (recorded)
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*recorded);
    }

    return boxpp::ServiceResult<DepositStarted>::ofError(internal("failed to create Payplay deposit transaction: " + error));
  }

  const std::string answerText = getJson<PayplayTopupCreated, PayplayTopupCreatedValidator>(*answer.data);
  // Today BadRequestExceptions the core turns into its failure row and a 500 (PayplayPp.cpp:870-879).
  if (!answer.data->order())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "missing 'order' wrapped object! response body: '" + answerText + "'"));
  }

  const PayplayTopupOrder& order = *answer.data->order();
  if (!order.acquiring_url())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "no redirect url retrieved! response body: '" + answerText + "'"));
  }

  const std::optional<boxpp::ServiceError> recorded = recordAlone(billing_,
                                                                  getDepositRow(context,
                                                                                billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
                                                                                billing_.getExchange().getBaseCurrency(),
                                                                                *baseFunds.value,
                                                                                *baseFee.value,
                                                                                order.order_number().value_or(""),
                                                                                json,
                                                                                answerText));

  if (recorded)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*recorded);
  }

  // TODO(billing): today any acquiring_url text goes back to the player; here one that isn't an http(s) URL
  // is left out of the answer (DepositStarted.url is a Url). Today: PayplayPp.cpp:250.
  return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                .transaction_uuid = context.transaction_uuid(),
                                                                .url              = billing_api::Url::create(*order.acquiring_url()).value,
                                                                .transaction_id   = std::nullopt,
                                                              }),
                                                              "DepositStarted"));
}

boxpp::ServiceResult<PspAnswer> PayplayIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  const std::optional<PayplaySettings>& settings = billing_.getSettings().psps().payplay();
  if (!settings || !api_)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "Payplay has no settings (psps.payplay)"));
  }

  const PaymentTransactionData& original                        = context.original_row();
  const std::int64_t funds                                      = original.amount().value();
  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = tx.getHintsOf(payplay);
  if (!hintsOf.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(hintsOf));
  }

  // The payout is in USDT, hard-coded. Today: PayplayPp.cpp:682.
  if (const std::optional<std::string> currencyRefusal = getCurrencyRefusal(*hintsOf.value, billing_api::Currency::USDT, "withdraw"))
  {
    // TODO(billing): a withdrawal failure with a deposit code (FundsInvalidCurrency); kept. Today:
    // PayplayPp.cpp:674-686.
    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::DepositErrorCode::FundsInvalidCurrency, *currencyRefusal));
  }

  // USD → USDT is 1:1 (relabelled, money::Exchange::convert).
  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp = billing_.getExchange().getFromBaseToPsp(funds, original.currency_id(), billing_api::Currency::USDT);
  if (!fromBaseToPsp.ok())
  {
    // TODO(billing): today a WithdrawalConversionToPaymentProviderCurrencyFailed row (a refund) is written,
    // then InternalErrorException(DepositCurrencyConversionFailed, a deposit code) rolls it back with the
    // approval: a 500. Here nothing is written and the approval rolls back, the same end state. Today:
    // PayplayPp.cpp:688-729.
    const std::string errorJson = getErrorJson(billing_api::toInt(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed),
                                               "to payment currency funds: " + fromBaseToPsp.error->message());

    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorJson));
  }

  const boxpp::StorageResult<std::optional<PspData>> psp = tx.getPsp(payplay);
  if (!psp.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(psp));
  }

  if (!*psp.value)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "no psp row for Payplay"));
  }

  // withdrawal_fee_ratio 0 and the fixed fee skipped for Payplay: the fee is 0 ("Payplay's crypto net fee
  // is substracted already", BasePp.cpp:73-75).
  const std::int64_t fee       = money::getPspFee(**psp.value, *fromBaseToPsp.value, false, true);
  const std::int64_t totalUsdt = *fromBaseToPsp.value - fee;

  // TODO(billing): the wallet isn't checked and the network is always TRC20; kept. Today: PayplayPp.cpp:888-892.
  const boxpp::CreateResult<PayplayPayoutRequest> body = PayplayPayoutRequestValidator::create({
    .amount      = money::getDecimalText(totalUsdt),
    .currency    = billing_api::toStringStd(billing_api::Currency::USDT),
    .external_id = original.uuid().toString(),
    .network     = billing_api::toStringStd(billing_api::PayplayNetwork::Trc20),
    .wallet      = context.request().crypto_wallet().value_or(""),
  });

  if (!body.model)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "Payplay payout request: " + body.error.value_or("")));
  }

  // TODO(billing): today the payout request (the wallet) is logged at INFO (bug 13); not logged here.
  // Today: PayplayPp.cpp:907.
  const boxpp::ClientResult<PayplayPayoutCreated> answer = api_->createWithdrawal(body.model->fields(), {.slug = settings->slug()});
  if (!answer.ok() || !answer.data)
  {
    // TODO(billing): review — changed from today: a failed payout (a network error, a status other than
    // 200) wrote a WithdrawalRequestDeclinedByPaymentProvider row (a refund) and returned a JSON array
    // ["error", …] that finalizeWithdrawalApproval didn't see as an error: the refund and the approval
    // were committed and the player told the payout was requested (bug 1). Here it fails as
    // BadGateway and the whole approval rolls back, as today's other error path does: the withdrawal
    // stays approvable, its money pending. Today: PayplayPp.cpp:771-786, WithdrawalAPI.cpp:1441-1463.
    return boxpp::ServiceResult<PspAnswer>::ofError(badGateway("failed to create Payplay withdrawal transaction: " + answer.error.value_or("no answer")));
  }

  const std::string json                       = getJson<PayplayPayoutCreated, PayplayPayoutCreatedValidator>(*answer.data);
  const PayplayPayoutTransaction* const payout = answer.data->transactions() ? boxpp::firstOf(*answer.data->transactions()) : nullptr;
  if (payout == nullptr)
  {
    // Today a BadRequestException caught as std::exception: withdrawalCreationFail's object, so the
    // approval rolls back (PayplayPp.cpp:787-789, 931-935).
    // TODO(billing): the error code is DepositPreparationFailed, a deposit code (bug 11); here the failure
    // is BadGateway. Today: PayplayPp.cpp:933.
    return boxpp::ServiceResult<PspAnswer>::ofError(
      badGateway("failed to create Payplay withdrawal transaction: missing 'transactions' data! response body: '" + json + "'"));
  }

  const std::optional<billing_api::CentsOrZero> rowFee = payments::getCentsOrZero(fee);
  const std::optional<billing_api::CentsOrZero> noTax  = payments::getCentsOrZero(0);
  if (!rowFee || !noTax)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "Payplay payout fee is negative"));
  }

  // Today: WithdrawalRequestApprovedByPaymentProvider of the requested amount, in USD unconverted (bug 10),
  // the USDT fee (0), the payment method of the request, no balance effect (PayplayPp.cpp:799-824).
  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(original, billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider);
  fields.fee                               = *rowFee;
  fields.country_tax                       = *noTax;
  fields.psp_id                            = payplay;
  fields.psp_transaction_id                = payments::getPspTxId(payout->id().value_or(""));
  fields.request_to_psp                    = payments::getPayload(getJson<PayplayPayoutRequest, PayplayPayoutRequestValidator>(*body.model));
  fields.psp_response                      = payments::getPayload(json);
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*row.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing_.getSettings(), *row.value);
  if (!recorded.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*recorded.error);
  }

  return boxpp::ServiceResult<PspAnswer>::of(expectValid(PspAnswerValidator::create({
                                                           .answer = R"({"withdrawal_info":"withdrawal requested succesfully"})",
                                                         }),
                                                         "PspAnswer"));
}

std::optional<boxpp::ServiceError> PayplayIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<PayplaySettings>& settings = billing_.getSettings().psps().payplay();
  if (!settings)
  {
    return internal("Payplay has no settings (psps.payplay)");
  }

  return getSignatureRefusal(request, settings->deposit_webhook_api_key(), depositMissingText);
}

std::optional<boxpp::ServiceError> PayplayIntegration::checkWithdrawalSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<PayplaySettings>& settings = billing_.getSettings().psps().payplay();
  if (!settings)
  {
    return internal("Payplay has no settings (psps.payplay)");
  }

  return getSignatureRefusal(request, settings->withdrawal_webhook_api_key(), withdrawalMissingText);
}

std::optional<boxpp::ServiceError> PayplayIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::ServiceResult<nlohmann::ordered_json> callback = getCallback(request, depositMissingText);
  if (!callback.ok())
  {
    return callback.error;
  }

  const boxpp::ServiceResult<PayplayDepositTransaction> depositTransaction = getDepositTransaction(*callback.value);
  if (!depositTransaction.ok())
  {
    return depositTransaction.error;
  }

  const std::string uuidText            = depositTransaction.value->external_order_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(uuidText).value;
  if (!uuid)
  {
    // Today the lookup by a text that is no uuid finds nothing.
    return badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuidText);
  }

  return recordDepositCallback(billing_, *uuid, *depositTransaction.value, *callback.value);
}

std::optional<boxpp::ServiceError> PayplayIntegration::withdrawalWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::ServiceResult<nlohmann::ordered_json> callback = getCallback(request, withdrawalMissingText);
  if (!callback.ok())
  {
    return callback.error;
  }

  const boxpp::ServiceResult<PayplayWithdrawalTransaction> withdrawalTransaction = getWithdrawalTransaction(*callback.value);
  if (!withdrawalTransaction.ok())
  {
    return withdrawalTransaction.error;
  }

  const std::string uuidText            = withdrawalTransaction.value->external_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(uuidText).value;
  if (!uuid)
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuidText);
  }

  return recordPayoutCallback(billing_, *uuid, *withdrawalTransaction.value, *callback.value);
}

} // namespace billing::psps::payplay
