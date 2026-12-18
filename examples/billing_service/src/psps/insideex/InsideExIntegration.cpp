#include "psps/insideex/InsideExIntegration.hpp"

#include "billing/payments/Recorder.hpp"
#include "generated/cpp/clients/InsideExApiApiClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/psps/InsideExDepositCreatedValidator.hpp"
#include "generated/cpp/models/psps/InsideExDepositDataValidator.hpp"
#include "generated/cpp/models/psps/InsideExDepositRequestValidator.hpp"
#include "generated/cpp/models/psps/InsideExPayerFieldsValidator.hpp"
#include "generated/cpp/models/psps/InsideExPayoutCreatedValidator.hpp"
#include "generated/cpp/models/psps/InsideExPayoutRequestValidator.hpp"
#include "generated/cpp/models/psps/InsideExSettings.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/crypto/Hashing.hpp"
#include "logic/money/Amounts.hpp"
#include "logic/money/Fees.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/insideex/InsideExCardMask.hpp"
#include "psps/insideex/InsideExErrorJson.hpp"
#include "psps/insideex/InsideExSignature.hpp"
#include "psps/insideex/InsideExWebhooks.hpp"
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

#include <boxpp/client/HttpTransport.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::insideex
{

namespace
{

constexpr billing_api::PspId insideEx                     = billing_api::PspId::InsideEx;
constexpr billing_api::DepositErrorCode preparationFailed = billing_api::DepositErrorCode::DepositPreparationFailed;

std::shared_ptr<billing_api::InsideExApiApiClient> getClient(const BillingService& billing) noexcept
{
  const std::optional<InsideExSettings>& settings = billing.getSettings().psps().insideex();
  if (!settings)
  {
    return nullptr;
  }

  const auto authenticated = std::make_shared<HeaderTransport>(billing.clientTransport(),
                                                               std::map<std::string, std::string>{
                                                                 {"x-api-key", settings->api_key()},
                                                               });

  // Today's timeout is cpprest's default, 30 s; no retries, as today.
  return std::make_shared<billing_api::InsideExApiApiClient>(authenticated, getPspClientSettings(settings->base_url(), std::chrono::milliseconds(30000)));
}

/// Today's provider-currency check (getPspCurrencies, ExchangeCalculator.cpp:201-213): the
/// provider's hints rows must include ARS. The text of the refusal, or std::nullopt.
std::optional<std::string> getCurrencyRefusal(const std::vector<PspHintsData>& hints, const std::string& direction) noexcept
{
  if (hints.empty())
  {
    return std::string("failed to determine payment provider currencies");
  }

  for (const PspHintsData& row : hints)
  {
    if (row.currency_id() == billing_api::Currency::ARS)
    {
      return std::nullopt;
    }
  }

  return "no payment provider currency match for player's " + direction + " currency";
}

/// Today's balance-code error when a row in ARS is asked for a player without an ARS balance
/// (BalanceController.cpp:212-218): the row is not written.
std::string noArsBalanceText(const billing_api::PlayerId& player) noexcept
{
  return "updateBalance: no balance found for player: " + std::to_string(player.value()) + " of type: RealMoney ARS";
}

/// One row of the deposit, after its DepositRequestedByPlayer row: today's TransactionParams{type, fee,
/// {}, InsideEx, {}, uuid, externalId, request, response} with `amount` in `currency`.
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
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(internal("InsideEx deposit row: amount or fee out of range"));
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
    .psp_id                   = insideEx,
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

/// Today's depositCurrencyConversionFail and the throw after it (InsideExPp.cpp:95-130, 146-163): a
/// DepositCurrencyConversionFailed row of the requested amount, then an exception the core turns into its
/// own DepositLinkGenerationByPaymentProviderFailed row and a 500.
/// TODO(billing): one failed conversion leaves two failure rows, kept (the core writes the second on
/// internal(DepositPreparationFailed)). Today: InsideExPp.cpp:146-163, DepositAPI.cpp:512-538.
boxpp::ServiceResult<DepositStarted> conversionFailed(BillingService& billing, const DepositContext& context, const std::string& errorText) noexcept
{
  const DepositRequest& request = context.request();

  const std::optional<boxpp::ServiceError> recorded = recordAlone(billing,
                                                                  getDepositRow(context,
                                                                                billing_api::TransactionType::DepositCurrencyConversionFailed,
                                                                                request.funds().currency_id(),
                                                                                request.funds().amount().value(),
                                                                                0,
                                                                                "",
                                                                                getJson<DepositRequest, DepositRequestValidator>(request),
                                                                                errorText));

  if (recorded)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*recorded);
  }

  const std::string errorJson = getErrorJson(billing_api::toInt(billing_api::DepositErrorCode::DepositCurrencyConversionFailed), errorText);
  return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, errorJson));
}

/// The pay link request (InsideExPp.cpp:865-874): `data` and its `fields`, joined by hand.
boxpp::ServiceResult<InsideExDepositRequest>
getDepositRequest(const InsideExSettings& settings, const DepositContext& context, const std::string& uuidText, std::int64_t totalArs) noexcept
{
  const DepositRequest& request = context.request();

  const boxpp::CreateResult<InsideExDepositData> data = InsideExDepositDataValidator::create({
    .amount       = money::getDecimalText(totalArs),
    .callback_url = settings.deposit_webhook_url().value(),
    .currency     = billing_api::toStringStd(billing_api::Currency::ARS),
    .customer_id  = std::to_string(context.profile().player_id().value()),
    .order_id     = uuidText,
    .redirect_url = settings.result_url().value() + uuidText,
  });

  const boxpp::CreateResult<InsideExPayerFields> payer = InsideExPayerFieldsValidator::create({
    .first_name = request.first_name().value_or(""),
    .last_name  = request.last_name().value_or(""),
    .notation   = settings.deposit_description(),
  });

  if (!data.model || !payer.model)
  {
    return boxpp::ServiceResult<InsideExDepositRequest>::ofError(
      internal(preparationFailed, "InsideEx deposit request: " + data.error.value_or(payer.error.value_or(""))));
  }

  nlohmann::json joined       = nlohmann::json::parse(getJson<InsideExDepositData, InsideExDepositDataValidator>(*data.model), nullptr, false);
  const nlohmann::json fields = nlohmann::json::parse(getJson<InsideExPayerFields, InsideExPayerFieldsValidator>(*payer.model), nullptr, false);
  if (!joined.is_object() || !fields.is_object())
  {
    return boxpp::ServiceResult<InsideExDepositRequest>::ofError(internal(preparationFailed, "InsideEx deposit request: a model wrote no JSON object"));
  }

  // TODO(boxpp): the dialect reserves the field name `fields` (every model has fields()), so the wire's
  // data.fields is added to the model's JSON here. nlohmann::json keeps keys sorted, today's wire order.
  joined["fields"] = fields; // safe: `joined` is an object (checked above)

  const boxpp::CreateResult<InsideExDepositRequest> made = InsideExDepositRequestValidator::create({
    .data = joined.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
  });

  if (!made.model)
  {
    return boxpp::ServiceResult<InsideExDepositRequest>::ofError(internal(preparationFailed, "InsideEx deposit request: " + made.error.value_or("")));
  }

  return boxpp::ServiceResult<InsideExDepositRequest>::of(*made.model);
}

/// The DepositLinkGeneratedByPaymentProvider row and the answer (InsideExPp.cpp:242-267).
boxpp::ServiceResult<DepositStarted> linkGenerated(BillingService& billing,
                                                   const DepositContext& context,
                                                   std::int64_t baseFunds,
                                                   std::int64_t baseFee,
                                                   const std::string& externalId,
                                                   const std::string& request,
                                                   const std::string& response,
                                                   const std::string& payUrl) noexcept
{
  const std::optional<boxpp::ServiceError> recorded = recordAlone(billing,
                                                                  getDepositRow(context,
                                                                                billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
                                                                                billing.getExchange().getBaseCurrency(),
                                                                                baseFunds,
                                                                                baseFee,
                                                                                externalId,
                                                                                request,
                                                                                response));

  if (recorded)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*recorded);
  }

  // TODO(billing): today any pay_url text goes back to the player (an empty one too); here one that isn't an
  // http(s) URL is left out of the answer (DepositStarted.url is a Url). Today: InsideExPp.cpp:267.
  return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                .transaction_uuid = context.transaction_uuid(),
                                                                .url              = billing_api::Url::create(payUrl).value,
                                                                .transaction_id   = std::nullopt,
                                                              }),
                                                              "DepositStarted"));
}

/// The payout request's fields (InsideExPp.cpp:923-932). `pocketAddress` is the full card-number field.
InsideExPayoutRequest::Fields
getPayoutFieldsOf(const InsideExSettings& settings, const WithdrawalContext& context, std::int64_t totalArs, const std::string& pocketAddress) noexcept
{
  const std::string uuidText = context.original_row().uuid().toString();
  return InsideExPayoutRequest::Fields{
    .amount         = money::getDecimalText(totalArs),
    .callback_url   = settings.withdrawal_webhook_url().value(),
    .currency       = billing_api::toStringStd(billing_api::Currency::ARS),
    .customer_id    = context.original_row().player_id().value(),
    .full_name      = context.request().card_holder_name().value_or(""),
    .ipn            = context.request().document_id().value_or(""),
    .order_id       = uuidText,
    .pocket_address = pocketAddress,
    .redirect_url   = settings.result_url().value() + uuidText,
  };
}

/// Today's checks before anything is read (InsideExPp.cpp:272-293, 485-499).
std::optional<boxpp::ServiceError> checkSignature(const nlohmann::json& callback, const std::string& apiKey) noexcept
{
  if (!callback.contains("data"))
  {
    return badRequest("missing 'data'");
  }

  const nlohmann::json::const_iterator found = callback.find("signature");
  const bool present                         = found != callback.end();
  if (present && !found->is_string())
  {
    // TODO(billing): today value("signature", "") throws on a non-string (a 500); kept as a failure.
    // Today: InsideExPp.cpp:277.
    return internal("InsideEx callback: 'signature' is not a string");
  }

  const std::string signature = present ? found->get<std::string>() : std::string();
  if (signature.empty())
  {
    return badRequest("could not extract 'signature'");
  }

  const std::optional<std::string> callbackSignature = getCallbackSignature(callback.at("data"), apiKey);
  if (!callbackSignature)
  {
    return internal("could not compute InsideEx's signature");
  }

  // TODO(billing): today's comparison is `==` (bug B20); this one takes constant time, same verdicts.
  if (!crypto::sameSignature(signature, *callbackSignature))
  {
    return badRequest("failed signature check");
  }

  return std::nullopt;
}

} // namespace

InsideExIntegration::InsideExIntegration(BillingService& billing) noexcept : billing_(billing), api_(getClient(billing))
{
}

billing_api::PspId InsideExIntegration::getPsp() const noexcept
{
  return insideEx;
}

boxpp::ServiceResult<DepositStarted> InsideExIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const DepositRequest& request = context.request();
  // TODO(billing): today a missing name throws BadRequestException(DepositInsufficientData), which the core
  // catches like any exception: its DepositLinkGenerationByPaymentProviderFailed row and a 500
  // DepositPreparationFailed; kept (the code DepositInsufficientData is lost, as today). Today:
  // InsideExPp.cpp:81-91, DepositAPI.cpp:512-538.
  if (request.first_name().value_or("").empty())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "No first name provided"));
  }

  if (request.last_name().value_or("").empty())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "No last name provided"));
  }

  const std::optional<InsideExSettings>& settings = billing_.getSettings().psps().insideex();
  if (!settings || !api_)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "InsideEx has no settings (psps.insideex)"));
  }

  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = billing_.getStorage().getHintsOf(insideEx);
  if (!hintsOf.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(boxpp::errorOf(hintsOf));
  }

  if (const std::optional<std::string> currencyRefusal = getCurrencyRefusal(*hintsOf.value, "deposit"))
  {
    // TODO(billing): review — changed from today: InternalErrorException(code, text, {}) throws while it
    // builds its JSON (`{}` is null, bug B5), so the core's failure row carries nlohmann's error instead of
    // this text; here the text the code meant. Still the core's row and a 500. Today: InsideExPp.cpp:133-144.
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, *currencyRefusal));
  }

  const boxpp::StorageResult<std::optional<PspData>> pspRow = billing_.getStorage().getPsp(insideEx);
  if (!pspRow.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(boxpp::errorOf(pspRow));
  }

  if (!*pspRow.value)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "no psp row for InsideEx"));
  }

  const Funds& funds                                     = request.funds();
  const std::int64_t requested                           = funds.amount().value();
  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp = billing_.getExchange().getFromBaseToPsp(requested, funds.currency_id(), billing_api::Currency::ARS);
  if (!fromBaseToPsp.ok())
  {
    return conversionFailed(billing_, context, "to payment currency funds: " + fromBaseToPsp.error->message());
  }

  // The fee grosses the ARS amount up (deposit_fee_ratio 0.07), rounded up, in ARS cents.
  const std::int64_t feeArs                          = money::getPspFee(**pspRow.value, *fromBaseToPsp.value, true, true);
  const std::int64_t totalArs                        = *fromBaseToPsp.value + feeArs;
  const boxpp::ServiceResult<std::int64_t> baseFunds = billing_.getExchange().toBase(requested, funds.currency_id());
  if (!baseFunds.ok())
  {
    return conversionFailed(billing_, context, "to base currency funds: " + baseFunds.error->message());
  }

  const boxpp::ServiceResult<std::int64_t> baseFee = billing_.getExchange().toBase(feeArs, billing_api::Currency::ARS);
  if (!baseFee.ok())
  {
    // TODO(billing): today's failure row here is in ARS (the fee's currency), which the player has no balance
    // in: updateBalance throws before writing it, and the core writes its own failure row with that error;
    // kept: no row of ours. Today: InsideExPp.cpp:165-171, BalanceController.cpp:212-218.
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, noArsBalanceText(context.profile().player_id())));
  }

  if (billing_.getSettings().allow_test_mode() && request.is_test().value_or(false))
  {
    // Today's __ALLOW_BOTS__ builds: no call, a dummy link (InsideExPp.cpp:209-218).
    return linkGenerated(billing_, context, *baseFunds.value, *baseFee.value, "", "null", R"({"pay_url":"DummyRedirectUrl"})", "DummyRedirectUrl");
  }

  const std::string uuidText                                        = context.transaction_uuid().toString();
  const boxpp::ServiceResult<InsideExDepositRequest> depositRequest = getDepositRequest(*settings, context, uuidText, totalArs);
  if (!depositRequest.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*depositRequest.error);
  }

  const std::string bodyText                               = getJson<InsideExDepositRequest, InsideExDepositRequestValidator>(*depositRequest.value);
  const boxpp::ClientResult<InsideExDepositCreated> answer = api_->createTransaction(depositRequest.value->fields());
  if (!answer.ok() || !answer.data)
  {
    // Today's depositCreationFail (InsideExPp.cpp:174-207, 226-232): its own failure row, then an error the
    // core answers as a generic 500 (the code dropped). internal() without a code: the core passes it on.
    // TODO(billing): the text says "Fourbill" (copy-paste, bug B16); kept. Today: InsideExPp.cpp:205.
    // TODO(boxpp): today's row keeps InsideEx's answer to a failed call (its JSON, or an HTML page as
    // {"description": …}); a ClientResult keeps only boxpp's error text. Today: InsideExPp.cpp:885-896.
    // TODO(billing): today a JSON answer longer than 8126 bytes was cut before parsing and so failed
    // (bug B11); here it is read whole. Today: InsideExPp.cpp:888.
    const std::string error = answer.error.value_or("no answer");

    const std::optional<boxpp::ServiceError> recorded = recordAlone(billing_,
                                                                    getDepositRow(context,
                                                                                  billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
                                                                                  billing_.getExchange().getBaseCurrency(),
                                                                                  *baseFunds.value,
                                                                                  *baseFee.value,
                                                                                  "",
                                                                                  bodyText,
                                                                                  error));

    if (recorded)
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*recorded);
    }

    return boxpp::ServiceResult<DepositStarted>::ofError(internal("failed to create Fourbill deposit transaction: " + error));
  }

  const std::string answerText = getJson<InsideExDepositCreated, InsideExDepositCreatedValidator>(*answer.data);
  if (!answer.data->pay_url())
  {
    // Today a BadRequestException the core turns into its failure row and a 500 (InsideExPp.cpp:909-913).
    return boxpp::ServiceResult<DepositStarted>::ofError(internal(preparationFailed, "no redirect url retrieved! response body: '" + answerText + "'"));
  }

  return linkGenerated(
    billing_, context, *baseFunds.value, *baseFee.value, answer.data->transaction_id().value_or(""), bodyText, answerText, *answer.data->pay_url());
}

boxpp::ServiceResult<PspAnswer> InsideExIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  const std::optional<InsideExSettings>& settings = billing_.getSettings().psps().insideex();
  if (!settings || !api_)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "InsideEx has no settings (psps.insideex)"));
  }

  const PaymentTransactionData& original                        = context.original_row();
  const std::int64_t funds                                      = original.amount().value();
  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = tx.getHintsOf(insideEx);
  if (!hintsOf.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(hintsOf));
  }

  if (const std::optional<std::string> currencyRefusal = getCurrencyRefusal(*hintsOf.value, "withdraw"))
  {
    // TODO(billing): a withdrawal failure with a deposit code (FundsInvalidCurrency); kept. Today:
    // InsideExPp.cpp:708-721.
    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::DepositErrorCode::FundsInvalidCurrency, *currencyRefusal));
  }

  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp = billing_.getExchange().getFromBaseToPsp(funds, original.currency_id(), billing_api::Currency::ARS);
  if (!fromBaseToPsp.ok())
  {
    // TODO(billing): today a WithdrawalConversionToPaymentProviderCurrencyFailed row (a refund) is written,
    // then InternalErrorException(DepositCurrencyConversionFailed, a deposit code: bug B17) rolls it back
    // with the approval: a 500. Here nothing is written and the approval rolls back, the same end state.
    // Today: InsideExPp.cpp:723-764.
    const std::string errorJson = getErrorJson(billing_api::toInt(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed),
                                               "to payment currency funds: " + fromBaseToPsp.error->message());

    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorJson));
  }

  const boxpp::StorageResult<std::optional<PspData>> psp = tx.getPsp(insideEx);
  if (!psp.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(psp));
  }

  if (!*psp.value)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "no psp row for InsideEx"));
  }

  // TODO(billing): the fee (withdrawal_fee_ratio 0.035) is computed on the base-currency amount and
  // subtracted from the ARS amount: the payout is barely reduced and the row's fee is in another currency
  // (bug B1); kept. Today: InsideExPp.cpp:801-803.
  const std::int64_t fee      = money::getPspFee(**psp.value, funds, false, true);
  const std::int64_t totalArs = *fromBaseToPsp.value - fee;
  // TODO(billing): pocket_address is the request's card_number, not its cbu_cvu (bug B24); kept. Today:
  // InsideExPp.cpp:931.
  const std::string pocketAddress = context.request().card_number().value_or("");

  const boxpp::CreateResult<InsideExPayoutRequest> kept =
    InsideExPayoutRequestValidator::create(getPayoutFieldsOf(*settings, context, totalArs, getMaskedPocketAddress(pocketAddress)));

  if (!kept.model)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "InsideEx payout request: " + kept.error.value_or("")));
  }

  const boxpp::ClientResult<InsideExPayoutCreated> answer = api_->createPayout(getPayoutFieldsOf(*settings, context, totalArs, pocketAddress));
  if (!answer.ok() || !answer.data)
  {
    // TODO(billing): review — changed from today: a failed payout (a network error, a status other than
    // 201) wrote a WithdrawalRequestDeclinedByPaymentProvider row (a refund) and returned a JSON array
    // ["error", …] that finalizeWithdrawalApproval didn't see as an error: the refund and the approval
    // were committed and the player told the payout was requested (bug B2). Here it fails as
    // BadGateway and the whole approval rolls back, as today's other error path does: the withdrawal
    // stays approvable, its money pending. Today: InsideExPp.cpp:810-820, WithdrawalAPI.cpp:1399-1418.
    return boxpp::ServiceResult<PspAnswer>::ofError(badGateway("failed to create InsideEx withdrawal transaction: " + answer.error.value_or("no answer")));
  }

  const std::optional<billing_api::CentsOrZero> rowFee = payments::getCentsOrZero(fee);
  const std::optional<billing_api::CentsOrZero> noTax  = payments::getCentsOrZero(0);
  if (!rowFee || !noTax)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "InsideEx payout fee is negative"));
  }

  // Today: WithdrawalRequestApprovedByPaymentProvider of the requested (base) amount, the base fee, the
  // payment method of the request, no balance effect (InsideExPp.cpp:830-855).
  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(original, billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider);
  fields.fee                               = *rowFee;
  fields.country_tax                       = *noTax;
  fields.psp_id                            = insideEx;
  fields.psp_transaction_id                = payments::getPspTxId(answer.data->payout_id().value_or(""));
  // TODO(billing): review — changed from today: the stored request has pocket_address masked (first 6 +
  // last 4); today the full card-number field is stored. Today: InsideExPp.cpp:850.
  fields.request_to_psp = payments::getPayload(getJson<InsideExPayoutRequest, InsideExPayoutRequestValidator>(*kept.model));
  fields.psp_response   = payments::getPayload(getJson<InsideExPayoutCreated, InsideExPayoutCreatedValidator>(*answer.data));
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

std::optional<boxpp::ServiceError> InsideExIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<InsideExSettings>& settings = billing_.getSettings().psps().insideex();
  if (!settings)
  {
    return internal("InsideEx has no settings (psps.insideex)");
  }

  const boxpp::ServiceResult<nlohmann::json> callback = getCallback(request.body());
  if (!callback.ok())
  {
    return callback.error;
  }

  // TODO(billing): review — changed from today: builds with __ALLOW_BOTS__ accepted a deposit callback with
  // "is_test": "true" signed with the literal key "DummySecretKey", which credits money without paying;
  // here every callback is checked with the real key, whatever allow_test_mode says. Today:
  // InsideExPp.cpp:283-290.
  return checkSignature(*callback.value, settings->api_key());
}

std::optional<boxpp::ServiceError> InsideExIntegration::checkWithdrawalSignature(const boxpp::HttpRequest& request) const noexcept
{
  return checkDepositSignature(request);
}

std::optional<boxpp::ServiceError> InsideExIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::ServiceResult<nlohmann::json> callback = getCallback(request.body());
  if (!callback.ok())
  {
    return callback.error;
  }

  const boxpp::ServiceResult<InsideExCallbackData> data = getData(*callback.value);
  if (!data.ok())
  {
    return data.error;
  }

  const std::string uuidText            = data.value->order_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(uuidText).value;
  if (!uuid)
  {
    // Today the lookup by a text that is no uuid finds nothing.
    return badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuidText);
  }

  return recordDepositCallback(billing_, *uuid, *data.value, *callback.value);
}

std::optional<boxpp::ServiceError> InsideExIntegration::withdrawalWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::ServiceResult<nlohmann::json> callback = getCallback(request.body());
  if (!callback.ok())
  {
    return callback.error;
  }

  const boxpp::ServiceResult<InsideExCallbackData> data = getData(*callback.value);
  if (!data.ok())
  {
    return data.error;
  }

  const std::string uuidText            = data.value->order_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(uuidText).value;
  if (!uuid)
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuidText);
  }

  return recordPayoutCallback(billing_, *uuid, *data.value, *callback.value);
}

} // namespace billing::psps::insideex
