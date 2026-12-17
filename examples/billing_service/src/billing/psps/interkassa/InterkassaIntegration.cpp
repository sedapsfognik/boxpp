#include "billing/psps/interkassa/InterkassaIntegration.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/crypto/Hashing.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/money/Fees.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/psps/interkassa/DecodedBodyForm.hpp"
#include "billing/psps/interkassa/InterkassaCalls.hpp"
#include "billing/psps/interkassa/InterkassaCheckouts.hpp"
#include "billing/psps/interkassa/InterkassaClients.hpp"
#include "billing/psps/interkassa/InterkassaPayoutDecision.hpp"
#include "billing/psps/interkassa/InterkassaSignature.hpp"
#include "billing/psps/interkassa/InterkassaWebhooks.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/transport/FormModel.hpp"
#include "generated/cpp/clients/InterkassaApiApiClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/Funds.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/psps/InterkassaDepositNotificationValidator.hpp"
#include "generated/cpp/models/psps/InterkassaPaymentRequestValidator.hpp"
#include "generated/cpp/models/psps/InterkassaRedirectValidator.hpp"
#include "generated/cpp/models/psps/InterkassaSettings.hpp"
#include "generated/cpp/models/psps/InterkassaWithdrawRequestValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "generated/cpp/types/Url.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/client/HttpTransport.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::psps::interkassa
{

namespace
{

// Every Interkassa deposit is in UAH, at the `ua` checkout (InterkassaP2PPp.cpp:114, 141).
constexpr billing_api::Currency depositCurrency = billing_api::Currency::UAH;
constexpr std::string_view depositGeo           = "ua";
// The payout's purse is always the checkout's USD one, whatever the base currency (InterkassaP2PPp.cpp:515).
constexpr billing_api::Currency purseCurrency = billing_api::Currency::USD;

boxpp::ServiceError preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

std::string dumped(const nlohmann::json& json) noexcept
{
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// The SCI form's fields, in the names SCI reads. TODO(boxpp): form:: encoding.
std::map<std::string, std::string> formOf(const InterkassaPaymentRequest& request) noexcept
{
  std::map<std::string, std::string> form{
    {"ik_act", std::string(InterkassaPaymentRequest::ik_act())},
    {"ik_am", request.ik_am()},
    {"ik_co_id", request.ik_co_id()},
    {"ik_cur", request.ik_cur()},
    {"ik_customer_first_name", request.ik_customer_first_name()},
    {"ik_customer_last_name", request.ik_customer_last_name()},
    {"ik_customer_phone", request.ik_customer_phone()},
    {"ik_desc", request.ik_desc()},
    {"ik_ia_u", std::string(request.ik_ia_u().value())},
    {"ik_int", std::string(InterkassaPaymentRequest::ik_int())},
    {"ik_payment_currency", request.ik_payment_currency()},
    {"ik_payment_method", std::string(InterkassaPaymentRequest::ik_payment_method())},
    {"ik_pm_no", std::string(request.ik_pm_no().value())},
    {"ik_result_url", std::string(request.ik_result_url().value())},
    {"ik_sub_acc_no", request.ik_sub_acc_no().toString()},
  };

  if (request.ik_sign())
  {
    form.insert_or_assign("ik_sign", *request.ik_sign());
  }

  return form;
}

/// The payout's form fields, in the names the withdraw API reads (`details[card]`, …: TODO(boxpp): wire
/// names; form:: encoding). The generated client of today always sent all 15, the PIX ones empty.
std::map<std::string, std::string> formOf(const InterkassaWithdrawRequest& request) noexcept
{
  return std::map<std::string, std::string>{
    {"amount", request.amount()},
    {"currency", request.currency()},
    {"action", std::string(InterkassaWithdrawRequest::action())},
    {"paymentNo", std::string(request.paymentNo().value())},
    {"purseId", request.purseId()},
    {"details[card]", request.details_card()},
    {"details[phone]", request.details_phone()},
    {"details[first_name]", request.details_first_name()},
    {"details[last_name]", request.details_last_name()},
    {"details[document_id]", request.details_document_id().value_or("")},
    {"details[pix_key]", request.details_pix_key().value_or("")},
    {"details[email]", request.details_email().value_or("")},
    {"method", std::string(InterkassaWithdrawRequest::method())},
    {"useShortAlias", std::string(InterkassaWithdrawRequest::useShortAlias())},
    {"calcKey", std::string(InterkassaWithdrawRequest::calcKey())},
  };
}

/// The provider's hints rows' currencies (today's ExchangeCalculator::getPspCurrencies).
boxpp::ServiceResult<std::vector<billing_api::Currency>> pspCurrencies(BillingTx& tx) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hints = tx.hintsOf(billing_api::PspId::InterKassa);
  if (!hints.ok())
  {
    return boxpp::ServiceResult<std::vector<billing_api::Currency>>::ofError(boxpp::errorOf(hints));
  }

  std::vector<billing_api::Currency> currencies;
  for (const PspHintsData& row : *hints.value)
  {
    currencies.push_back(row.currency_id());
  }

  return boxpp::ServiceResult<std::vector<billing_api::Currency>>::of(currencies);
}

/// Whether the provider's hints list UAH (InterkassaP2PPp.cpp:107-118). TODO(billing): review — changed from
/// today: today's exceptions here carried a null JSON that made their constructor throw (bug B6), so the text
/// the core stored was nlohmann's; here it is the text today's code meant.
std::optional<boxpp::ServiceError> checkCurrencies(BillingService& billing) noexcept
{
  const boxpp::ServiceResult<std::vector<billing_api::Currency>> currencies = billing.storage().read<std::vector<billing_api::Currency>>(
    [](BillingTx& tx)
    {
      return pspCurrencies(tx);
    });

  if (!currencies.ok())
  {
    return *currencies.error;
  }

  if (currencies.value->empty())
  {
    return preparationFailed("failed to determine payment provider currencies");
  }

  if (std::find(currencies.value->begin(), currencies.value->end(), depositCurrency) == currencies.value->end())
  {
    return preparationFailed("no payment provider currency match for player's deposit currency");
  }

  return std::nullopt;
}

/// The provider's deposit fee on `cents` of UAH (BasePp::calculateFee: gross-up at deposit_fee_ratio 0.07,
/// rounded up, plus the flat fee).
boxpp::ServiceResult<std::int64_t> feeOf(BillingService& billing, std::int64_t cents) noexcept
{
  const boxpp::StorageResult<std::optional<PspData>> psp = billing.storage().psp(billing_api::PspId::InterKassa);
  if (!psp.ok())
  {
    return boxpp::ServiceResult<std::int64_t>::ofError(boxpp::errorOf(psp));
  }

  if (!psp.value->has_value())
  {
    return boxpp::ServiceResult<std::int64_t>::ofError(preparationFailed("no psp row for InterKassa"));
  }

  return boxpp::ServiceResult<std::int64_t>::of(money::pspFee(**psp.value, cents, true, true));
}

/// Appends one row of the deposit in its own transaction.
boxpp::ServiceResult<PaymentTransactionData> recordRow(BillingService& billing, const NewPaymentTransactionData::Fields& fields) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  return billing.storage().write<PaymentTransactionData>(
    [&billing, &row](BillingTx& tx)
    {
      return payments::record(tx, billing.settings(), *row.value);
    });
}

/// Today's depositCurrencyConversionFail (InterkassaP2PPp.cpp:72-105): a DepositCurrencyConversionFailed row
/// for `cents` of `currency` (no balance effect), the request as the player sent it and the error text; the
/// answer is Internal DepositCurrencyConversionFailed (today's 500).
boxpp::ServiceError conversionFailed(
  BillingService& billing, const DepositContext& context, billing_api::Currency currency, std::int64_t cents, const std::string& errorText) noexcept
{
  const std::optional<billing_api::Cents> amount     = payments::cents(cents);
  const std::optional<billing_api::CentsOrZero> zero = payments::centsOrZero(0);
  if (!amount || !zero)
  {
    return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText);
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded =
    recordRow(billing,
              NewPaymentTransactionData::Fields{
                .uuid                     = context.transaction_uuid(),
                .player_id                = context.profile().player_id(),
                .type_id                  = billing_api::TransactionType::DepositCurrencyConversionFailed,
                .money_type_id            = context.request().funds().money_type_id(),
                .currency_id              = currency,
                .amount                   = *amount,
                .fee                      = *zero,
                .country_tax              = *zero,
                .resolution_id            = std::nullopt,
                .psp_id                   = billing_api::PspId::InterKassa,
                .player_payment_method_id = std::nullopt,
                .psp_transaction_id       = std::nullopt,
                .request_to_psp           = payments::payload(jsonOf<DepositRequest, DepositRequestValidator>(context.request())),
                .psp_response             = payments::payload(errorText),
                .commentary               = std::nullopt,
              });

  if (!recorded.ok())
  {
    return *recorded.error;
  }

  return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText);
}

/// The payment form request: every field but the signature (InterkassaP2PPp.cpp:150-165).
/// The player's first and last names and active phone, from account_service's profile (today a join on its
/// player and phone tables, InterkassaP2PPp.cpp:130-138); a missing one is sent empty, as today's NULL was.
/// TODO(billing): several active phone links picked one at random today (bug B19); the profile's is the latest.
boxpp::CreateResult<InterkassaPaymentRequest>
formRequestOf(const InterkassaSettings& settings, const DepositContext& context, const InterkassaCheckout& checkout, std::int64_t wholeHryvnias) noexcept
{
  const std::optional<billing_api::Url> resultUrl =
    billing_api::Url::create(std::string(settings.result_url().value()) + std::string(context.transaction_uuid().value())).value;
  if (!resultUrl)
  {
    return boxpp::CreateResult<InterkassaPaymentRequest>{
      .model = nullptr,
      .error = "the result URL with the uuid is not a URL",
    };
  }

  const BillingPlayerProfile& profile = context.profile();
  return InterkassaPaymentRequestValidator::create({
    .ik_am                  = std::to_string(wholeHryvnias),
    .ik_co_id               = checkout.id(),
    .ik_cur                 = billing_api::toStringStd(depositCurrency),
    .ik_customer_first_name = profile.first_name().value_or(""),
    .ik_customer_last_name  = profile.second_name().value_or(""),
    .ik_customer_phone      = profile.phone().value_or(""),
    .ik_desc                = settings.deposit_description(),
    .ik_ia_u                = settings.deposit_webhook_url(),
    .ik_payment_currency    = billing_api::toStringStd(depositCurrency),
    .ik_pm_no               = context.transaction_uuid(),
    .ik_result_url          = *resultUrl,
    .ik_sub_acc_no          = context.profile().player_id(),
    .ik_sign                = std::nullopt,
  });
}

/// The card holder's name split at its first space: first and last names; std::nullopt without a space.
std::optional<std::pair<std::string, std::string>> holderNames(const std::string& holder) noexcept
{
  const std::uint64_t space = holder.find(' ');
  if (space == std::string::npos)
  {
    return std::nullopt;
  }

  return std::pair<std::string, std::string>(std::string(boxpp::slice(holder, 0, space)), std::string(boxpp::slice(holder, space + 1)));
}

std::string withoutSpaces(const std::string& text) noexcept
{
  std::string kept = text;
  kept.erase(std::remove(kept.begin(), kept.end(), ' '), kept.end());
  return kept;
}

} // namespace

InterkassaIntegration::InterkassaIntegration(BillingService& billing) noexcept : billing_(billing), withdrawApi_(withdrawApiClient(billing))
{
}

billing_api::PspId InterkassaIntegration::psp() const noexcept
{
  return billing_api::PspId::InterKassa;
}

boxpp::ServiceResult<DepositStarted> InterkassaIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<InterkassaSettings>& configured = billing_.settings().psps().interkassa();
  if (!configured)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("InterKassa is not configured"));
  }

  const InterkassaSettings& settings = *configured;
  if (const std::optional<boxpp::ServiceError> refused = checkCurrencies(billing_))
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*refused);
  }

  const Funds& requested                             = context.request().funds();
  const boxpp::ServiceResult<std::int64_t> converted = billing_.exchange().fromBaseToPsp(requested.amount().value(), requested.currency_id(), depositCurrency);
  if (!converted.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      conversionFailed(billing_, context, requested.currency_id(), requested.amount().value(), "to payment currency funds: " + converted.error->message()));
  }

  const boxpp::ServiceResult<std::int64_t> fee = feeOf(billing_, *converted.value);
  if (!fee.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*fee.error);
  }

  // ceil(converted / 100 + fee / 100): whole hryvnias, rounded up (InterkassaP2PPp.cpp:128). TODO(billing):
  // the round-up (at most 1 UAH) is paid by the player and credited back by the webhook (nuance 7); kept.
  const std::int64_t total = money::wholeUnitsRoundedUp(*converted.value + *fee.value);

  // TODO(billing): every deposit is in UAH at the `ua` checkout, whatever the player's country; kept.
  const std::optional<InterkassaCheckout> checkout = checkoutFor(settings, depositGeo);
  if (!checkout)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("no such 'ua' geo found in Interkassa settings"));
  }

  const boxpp::CreateResult<InterkassaPaymentRequest> formRequest = formRequestOf(settings, context, *checkout, total);
  if (!formRequest.model)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("Interkassa payment form: " + formRequest.error.value_or("")));
  }

  std::map<std::string, std::string> form    = formOf(*formRequest.model);
  const std::optional<std::string> signature = interkassaSignature(form, settings.secret_key());
  if (!signature)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("Interkassa signature: OpenSSL failed"));
  }

  form.insert_or_assign("ik_sign", *signature);

  // Test builds only (today's __ALLOW_BOTS__): no call, a dummy URL (InterkassaP2PPp.cpp:168-176).
  const bool isTest                                       = billing_.settings().allow_test_mode() && context.request().is_test().value_or(false);
  const boxpp::ServiceResult<InterkassaRedirect> redirect = isTest
                                                              ? boxpp::ServiceResult<InterkassaRedirect>::of(expectValid(InterkassaRedirectValidator::create({
                                                                                                                           .action = "DummyRedirectUrl",
                                                                                                                           .answer = "null",
                                                                                                                         }),
                                                                                                                         "InterkassaRedirect"))
                                                              : requestPaymentForm(billing_.clientTransport(), settings, form);
  if (!redirect.ok())
  {
    // TODO(billing): our signed form and SCI's answer are not kept on a failure, only the text (bug B18); kept.
    return boxpp::ServiceResult<DepositStarted>::ofError(*redirect.error);
  }

  // TODO(billing): the conversions back to the base currency run after the payment form exists at
  // Interkassa: on a failure the player has a live form while billing answers 500, and a later webhook
  // still credits (bug B17); kept. The amount is the converted UAH back in the base currency (a round trip).
  const boxpp::ServiceResult<std::int64_t> baseAmount = billing_.exchange().toBase(*converted.value, depositCurrency);
  if (!baseAmount.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      conversionFailed(billing_, context, depositCurrency, *converted.value, "to base currency funds: " + baseAmount.error->message()));
  }

  const boxpp::ServiceResult<std::int64_t> baseFee = billing_.exchange().toBase(*fee.value, depositCurrency);
  if (!baseFee.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      conversionFailed(billing_, context, depositCurrency, *fee.value, "to base currency fee funds: " + baseFee.error->message()));
  }

  const std::optional<billing_api::Cents> amount         = payments::cents(*baseAmount.value);
  const std::optional<billing_api::CentsOrZero> feeCents = payments::centsOrZero(*baseFee.value);
  const std::optional<billing_api::CentsOrZero> zero     = payments::centsOrZero(0);
  if (!amount || !feeCents || !zero)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("Interkassa: the link row's amounts are out of range"));
  }

  const boxpp::ServiceResult<PaymentTransactionData> link = recordRow(billing_,
                                                                      NewPaymentTransactionData::Fields{
                                                                        .uuid          = context.transaction_uuid(),
                                                                        .player_id     = context.profile().player_id(),
                                                                        .type_id       = billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
                                                                        .money_type_id = requested.money_type_id(),
                                                                        .currency_id   = billing_.exchange().baseCurrency(),
                                                                        .amount        = *amount,
                                                                        .fee           = *feeCents,
                                                                        .country_tax   = *zero,
                                                                        .resolution_id = std::nullopt,
                                                                        .psp_id        = billing_api::PspId::InterKassa,
                                                                        .player_payment_method_id = std::nullopt,
                                                                        .psp_transaction_id       = std::nullopt,
                                                                        .request_to_psp           = payments::payload(dumped(nlohmann::json(form))),
                                                                        .psp_response             = payments::payload(redirect.value->answer()),
                                                                        .commentary               = std::nullopt,
                                                                      });

  if (!link.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*link.error);
  }

  // TODO(billing): DepositStarted's url is a Url; today any action (and the test builds' "DummyRedirectUrl")
  // was passed on as text. One that isn't an absolute URL is logged and left out here.
  const std::optional<billing_api::Url> url = billing_api::Url::create(redirect.value->action()).value;
  if (!url)
  {
    spdlog::error("[billing] Interkassa's payment form action for {} is not a URL", std::string(context.transaction_uuid().value()));
  }

  return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                .transaction_uuid = context.transaction_uuid(),
                                                                .url              = url,
                                                                .transaction_id   = std::nullopt,
                                                              }),
                                                              "DepositStarted"));
}

boxpp::ServiceResult<PspAnswer> InterkassaIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  const std::optional<InterkassaSettings>& configured = billing_.settings().psps().interkassa();
  if (!configured || !withdrawApi_)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("InterKassa is not configured"));
  }

  const InterkassaSettings& settings     = *configured;
  const PaymentTransactionData& original = context.original_row();

  // Nothing before the payout writes a row: what today's code wrote on these failures was rolled back with
  // the approval (its caller answers 500 without a commit), so the net effect is the same.
  // TODO(billing): today's errors here are deposit codes (FundsInvalidCurrency, DepositCurrencyConversionFailed;
  // bug B20) and lost their text (bug B6); the codes are kept, the texts are today's intended ones.
  const boxpp::ServiceResult<std::vector<billing_api::Currency>> currencies = pspCurrencies(tx);
  if (!currencies.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*currencies.error);
  }

  if (currencies.value->empty())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::DepositErrorCode::FundsInvalidCurrency, "failed to determine payment provider currencies"));
  }

  // TODO(account_service): the traffic country's letters (today PlayerData::getTrafficCountryCode);
  // BillingPlayerProfile's traffic_country_code is requested (docs/requests/unityfinance-interkassa.md).
  const std::optional<std::string>& country = context.profile().traffic_country_code();
  if (!country)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal("could not retrieve country code for withdrawal preparation for playerId: " + original.player_id().toString()));
  }

  // The payout is in the base currency: the withdrawal's amount converted to itself (InterkassaP2PPp.cpp:433, 469).
  const billing_api::Currency base                   = billing_.exchange().baseCurrency();
  const boxpp::ServiceResult<std::int64_t> converted = billing_.exchange().fromBaseToPsp(original.amount().value(), original.currency_id(), base);
  if (!converted.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, "to payment currency funds: " + converted.error->message()));
  }

  const std::string geo                            = crypto::toLower(*country);
  const std::optional<InterkassaCheckout> checkout = checkoutFor(settings, geo);
  if (!checkout)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("no such '" + geo + "' geo found in Interkassa settings"));
  }

  const std::optional<std::pair<std::string, std::string>> names = holderNames(context.request().card_holder_name().value_or(""));
  if (!names)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(badRequest("incorrect card holder name provided - both first and last name required"));
  }

  // "Without the country code and '+'": the first three characters. TODO(billing): wrong for +7 (KZ) and
  // any other prefix length (bug B3); kept. TODO(billing): review — changed from today: a phone shorter than
  // three characters threw std::out_of_range (a 500); here it is Internal.
  const std::string phone = context.request().phone_number().value_or("");
  if (phone.size() < 3)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("the phone number has no country code to strip: '" + phone + "'"));
  }

  // TODO(billing): review — changed from today: a checkout without a USD purse (the `ua` one) threw
  // std::out_of_range, a 500 (bug B5); here it is Internal with a text.
  const std::optional<std::string> purse = purseFor(*checkout, purseCurrency);
  if (!purse)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("the Interkassa checkout " + checkout->id() + " has no USD purse"));
  }

  // TODO(billing): whole units by integer division: the cents of every payout are dropped (bug B7), and the
  // configured withdrawal fee (0.02) is never applied (bug B8); kept.
  const boxpp::CreateResult<InterkassaWithdrawRequest> payout = InterkassaWithdrawRequestValidator::create({
    .amount              = std::to_string(*converted.value / 100),
    .currency            = billing_api::toStringStd(base),
    .paymentNo           = context.approval_row().uuid(),
    .purseId             = *purse,
    .details_card        = withoutSpaces(context.request().card_number().value_or("")),
    .details_phone       = std::string(boxpp::slice(phone, 3)),
    .details_first_name  = names->first,
    .details_last_name   = names->second,
    .details_document_id = std::nullopt,
    .details_pix_key     = std::nullopt,
    .details_email       = std::nullopt,
  });

  if (!payout.model)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("Interkassa payout: " + payout.error.value_or("")));
  }

  const std::map<std::string, std::string> form = formOf(*payout.model);
  // The same Authorization and Ik-Api-Account-Id on both calls (InterkassaP2PPp.cpp:492-495, 563).
  const std::map<std::string, std::string> headers = withdrawApiHeaders(settings, *checkout);

  // TODO(billing): the calls run inside the approval's transaction, holding the payment's lock; when the
  // provider took the payout but billing rolls back, the PRM can approve again: a second payout with the same
  // paymentNo (bug B26); kept.
  const boxpp::ServiceResult<InterkassaWithdrawAnswer> posted = postWithdrawal(billing_.clientTransport(), settings, form, headers);
  const std::string postFailure                               = posted.ok() ? "" : "withdrawal request failed: " + posted.error->message();
  const boxpp::ClientResult<InterkassaWithdrawalList> found =
    withdrawApi_->withdrawalsByPaymentNo({.paymentNo = context.approval_row().uuid()}, settings.api_key(), checkout->id());
  if (!found.data)
  {
    spdlog::error("[billing] Interkassa's withdrawal by paymentNo {}: {}", std::string(context.approval_row().uuid().value()), found.error.value_or(""));
  }

  const InterkassaPayoutDecision decision =
    payoutDecision(posted.value, postFailure, found.data ? std::optional<InterkassaWithdrawalList>(*found.data) : std::nullopt);
  if (!decision.accepted())
  {
    // Today's instantDeclineWithdrawalRequestByPsp wrote a junk player_payment_method (the text as
    // its data, bug B21), the WithdrawalRequestDeclinedByPaymentProvider row and Interkassa's own refund, then
    // answered an "error" whose code is an UpdateBalanceReason (bug B22): its caller rolled all of it back with
    // the approval (WithdrawalAPI.cpp:1268-1287). So nothing is written here and the approval fails the same.
    return boxpp::ServiceResult<PspAnswer>::ofError(badGateway("interkassa responded: " + decision.text()));
  }

  const std::optional<billing_api::Cents> amount     = payments::cents(*converted.value);
  const std::optional<billing_api::CentsOrZero> zero = payments::centsOrZero(0);
  if (!amount || !zero)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("an Interkassa payout amount is out of range"));
  }

  // TODO(billing): today's request column is json_t{params}: the 12 fields it named; here the 15 the form sends.
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::newRow(NewPaymentTransactionData::Fields{
    .uuid                     = context.approval_row().uuid(),
    .player_id                = original.player_id(),
    .type_id                  = billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
    .money_type_id            = original.money_type_id(),
    .currency_id              = base,
    .amount                   = *amount,
    .fee                      = *zero,
    .country_tax              = *zero,
    .resolution_id            = std::nullopt,
    .psp_id                   = billing_api::PspId::InterKassa,
    .player_payment_method_id = original.player_payment_method_id(),
    .psp_transaction_id       = std::nullopt,
    .request_to_psp           = payments::payload(dumped(nlohmann::json(form))),
    .psp_response             = payments::payload(decision.text()),
    .commentary               = std::nullopt,
  });

  if (!row.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*row.error);
  }

  // WithdrawalRequestApproveByPp: state only, the money stays pending. TODO(billing): no webhook and no running
  // poller settles it: an accepted Interkassa payout stays here, pending, until handled by hand (bug B13).
  const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing_.settings(), *row.value);
  if (!recorded.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*recorded.error);
  }

  const nlohmann::json answer{{"withdrawal_info", decision.text()}};
  return boxpp::ServiceResult<PspAnswer>::of(expectValid(PspAnswerValidator::create({.answer = dumped(answer)}), "PspAnswer"));
}

std::optional<boxpp::ServiceError> InterkassaIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<InterkassaSettings>& configured = billing_.settings().psps().interkassa();
  if (!configured)
  {
    return internal("InterKassa is not configured");
  }

  const std::map<std::string, std::string> fields = decodedBodyForm(request.body());
  // TODO(billing): review — changed from today: in test builds (__ALLOW_BOTS__) a webhook with is_test=true was
  // checked with the key "DummySecretKey" and the checkout "DummyCheckoutId" (InterkassaP2PPp.cpp:230-237,
  // 279), so anyone could approve a deposit there; here the configured ones always (HANDOVER S5).
  if (!interkassaWebhookSigned(fields, configured->secret_key()))
  {
    return badRequest("failed signature check");
  }

  return std::nullopt;
}

std::optional<boxpp::ServiceError> InterkassaIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const std::optional<InterkassaSettings>& configured = billing_.settings().psps().interkassa();
  if (!configured)
  {
    return internal("InterKassa is not configured");
  }

  const std::map<std::string, std::string> fields = decodedBodyForm(request.body());
  // TODO(billing): today a missing field read as "" and failed later (a missing ik_am was a 500); here a
  // webhook without one of the required fields answers 400 before the payment is read.
  const boxpp::CreateResult<InterkassaDepositNotification> notification =
    formModel<InterkassaDepositNotification, InterkassaDepositNotificationValidator>(fields);
  if (!notification.model)
  {
    return badRequest("Interkassa webhook: " + notification.error.value_or(""));
  }

  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(notification.model->ik_pm_no()).value;
  if (!uuid)
  {
    return badRequest("failed to find transaction by uuid: " + notification.model->ik_pm_no());
  }

  return recordDepositCallback(billing_, *configured, *notification.model, fields, *uuid);
}

} // namespace billing::psps::interkassa
