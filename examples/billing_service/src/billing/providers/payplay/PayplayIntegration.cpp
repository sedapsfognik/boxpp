#include "billing/providers/payplay/PayplayIntegration.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/money/Fees.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/payplay/PayplayErrorJson.hpp"
#include "billing/storage/ProviderCatalog.hpp"
#include "billing/transport/HeaderTransport.hpp"
#include "generated/cpp/clients/PayplayApiApiClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/PayplayNetworkConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/ProviderAnswerValidator.hpp"
#include "generated/cpp/models/providers/PayplayMerchantPathValidator.hpp"
#include "generated/cpp/models/providers/PayplayPayoutCreatedValidator.hpp"
#include "generated/cpp/models/providers/PayplayPayoutRequestValidator.hpp"
#include "generated/cpp/models/providers/PayplaySettings.hpp"
#include "generated/cpp/models/providers/PayplayTopupCreatedValidator.hpp"
#include "generated/cpp/models/providers/PayplayTopupRequestValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "generated/cpp/models/storage/ProviderHintsData.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace billing::providers::payplay
{

namespace
{

constexpr billing_api::PspId payplay                      = billing_api::PspId::Payplay;
constexpr billing_api::DepositErrorCode preparationFailed = billing_api::DepositErrorCode::DepositPreparationFailed;

std::shared_ptr<billing_api::PayplayApiApiClient> clientOf(const Billing& billing) noexcept
{
  const std::optional<PayplaySettings>& settings = billing.settings().providers().payplay();
  if (!settings)
  {
    return nullptr;
  }
  const auto authenticated = std::make_shared<HeaderTransport>(billing.transport(),
                                                               std::map<std::string, std::string>{
                                                                 {"Authorization", "Bearer " + settings->api_key()},
                                                               });
  // Today's timeout is cpprest's default, 30 s; no retries, as today.
  return std::make_shared<billing_api::PayplayApiApiClient>(
    authenticated, billing_api::PayplayApiApiClient::JwtProvider{}, "", settings->base_url().value(), std::chrono::milliseconds(30000));
}

/// The merchant slug both paths carry (payments.payplay.slug).
Outcome<PayplayMerchantPath> merchantOf(const PayplaySettings& settings) noexcept
{
  const boxpp::CreateResult<PayplayMerchantPath> path = PayplayMerchantPathValidator::create(PayplayMerchantPath::Fields{
    .slug = settings.slug(),
  });
  if (!path.model)
  {
    return Outcome<PayplayMerchantPath>::fail(internal("Payplay's slug: " + path.error.value_or("")));
  }
  return Outcome<PayplayMerchantPath>::of(*path.model);
}

/// Today's provider-currency check (getPaymentProviderCurrencies, ExchangeCalculator.cpp:201-213): the
/// provider's hints rows must include `currency`. The text of the refusal, or std::nullopt.
std::optional<std::string> currencyRefusal(const std::vector<ProviderHintsData>& hints, billing_api::Currency currency, const std::string& direction) noexcept
{
  if (hints.empty())
  {
    return std::string("failed to determine payment provider currencies");
  }
  for (const ProviderHintsData& row : hints)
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
Outcome<NewPaymentTransactionData> depositRow(const DepositContext& context,
                                              billing_api::TransactionType type,
                                              billing_api::Currency currency,
                                              std::int64_t amount,
                                              std::int64_t fee,
                                              const std::string& externalId,
                                              const std::string& request,
                                              const std::string& response) noexcept
{
  const std::optional<billing_api::Cents> rowAmount    = payments::cents(amount);
  const std::optional<billing_api::CentsOrZero> rowFee = payments::centsOrZero(fee);
  const std::optional<billing_api::CentsOrZero> noTax  = payments::centsOrZero(0);
  if (!rowAmount || !rowFee || !noTax)
  {
    return Outcome<NewPaymentTransactionData>::fail(internal("Payplay deposit row: amount or fee out of range"));
  }
  return payments::newRow(NewPaymentTransactionData::Fields{
    .uuid                            = context.transaction_uuid(),
    .player_id                       = context.request().player_id(),
    .type_id                         = type,
    .money_type_id                   = context.request().funds().money_type_id(),
    .currency_id                     = currency,
    .amount                          = *rowAmount,
    .fee                             = *rowFee,
    .country_tax                     = *noTax,
    .resolution_id                   = std::nullopt,
    .psp_id                          = payplay,
    .player_payment_method_id        = std::nullopt,
    .payment_provider_transaction_id = payments::pspTxId(externalId),
    .request_to_payment_provider     = payments::payload(request),
    .payment_provider_response       = payments::payload(response),
    .commentary                      = std::nullopt,
  });
}

/// Appends one row in its own transaction (today's TransactionGuard around updateBalance).
std::optional<Failure> recordAlone(Billing& billing, const Outcome<NewPaymentTransactionData>& row) noexcept
{
  if (!row.ok())
  {
    return row.failure;
  }
  return billing.storage().writeStatus(
    [&](BillingTx& tx) -> std::optional<Failure>
    {
      return payments::record(tx, billing.settings(), *row.value).failure;
    });
}

/// Today's depositCurrencyConversionFail and the throw after it (PayplayPp.cpp:87-121, 133-160): a
/// DepositCurrencyConversionFailed row of `funds` in `currency`, then an exception the core turns into
/// its own DepositLinkGenerationByPaymentProviderFailed row and a 500.
/// TODO(billing): one failed conversion leaves two failure rows, kept (the core writes the second on
/// internal(DepositPreparationFailed)). Today: PayplayPp.cpp:133-160, DepositAPI.cpp:512-538.
Outcome<DepositStarted>
conversionFailed(Billing& billing, const DepositContext& context, billing_api::Currency currency, std::int64_t funds, const std::string& errorText) noexcept
{
  const std::optional<Failure> recorded = recordAlone(billing,
                                                      depositRow(context,
                                                                 billing_api::TransactionType::DepositCurrencyConversionFailed,
                                                                 currency,
                                                                 funds,
                                                                 0,
                                                                 "",
                                                                 jsonOf<DepositRequest, DepositRequestValidator>(context.request()),
                                                                 errorText));
  if (recorded)
  {
    return Outcome<DepositStarted>::fail(*recorded);
  }
  const std::string thrown = errorJson(billing_api::toInt(billing_api::DepositErrorCode::DepositCurrencyConversionFailed), errorText);
  return Outcome<DepositStarted>::fail(internal(preparationFailed, thrown));
}

} // namespace

PayplayIntegration::PayplayIntegration(billing::Billing& billing) noexcept : billing_(billing), api_(clientOf(billing))
{
}

billing_api::PspId PayplayIntegration::provider() const noexcept
{
  return payplay;
}

Outcome<DepositStarted> PayplayIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<PayplaySettings>& settings = billing_.settings().providers().payplay();
  if (!settings || !api_)
  {
    return Outcome<DepositStarted>::fail(internal(preparationFailed, "Payplay has no settings (providers.payplay)"));
  }
  const Outcome<PayplayMerchantPath> merchant = merchantOf(*settings);
  if (!merchant.ok())
  {
    return Outcome<DepositStarted>::fail(internal(preparationFailed, merchant.failure->description()));
  }
  const Outcome<std::vector<ProviderHintsData>> hints = billing_.storage().read<std::vector<ProviderHintsData>>(
    [](BillingTx& tx) -> Outcome<std::vector<ProviderHintsData>>
    {
      return storage::hintsOf(tx, payplay);
    });
  if (!hints.ok())
  {
    return Outcome<DepositStarted>::fail(*hints.failure);
  }
  // The top-up is priced in USD, hard-coded ("TODO: improve this?"). Today: PayplayPp.cpp:131.
  if (const std::optional<std::string> refused = currencyRefusal(*hints.value, billing_api::Currency::USD, "deposit"))
  {
    // TODO(billing): review — changed from today: InternalErrorException(code, text, {}) throws while it
    // builds its JSON (`{}` is null), so the core's failure row carries nlohmann's error instead of this
    // text; here the text the code meant. Still the core's row and a 500. Today: PayplayPp.cpp:124-135.
    return Outcome<DepositStarted>::fail(internal(preparationFailed, *refused));
  }
  const Outcome<std::optional<PaymentProviderData>> providerRow = billing_.storage().read<std::optional<PaymentProviderData>>(
    [](BillingTx& tx) -> Outcome<std::optional<PaymentProviderData>>
    {
      return storage::provider(tx, payplay);
    });
  if (!providerRow.ok())
  {
    return Outcome<DepositStarted>::fail(*providerRow.failure);
  }
  if (!*providerRow.value)
  {
    return Outcome<DepositStarted>::fail(internal(preparationFailed, "no payment_provider row for Payplay"));
  }
  const DepositRequest& request            = context.request();
  const Funds& funds                       = request.funds();
  const std::int64_t requested             = funds.amount().value();
  const Outcome<std::int64_t> convertedUsd = billing_.exchange().fromBaseToProvider(requested, funds.currency_id(), billing_api::Currency::USD);
  if (!convertedUsd.ok())
  {
    return conversionFailed(billing_, context, funds.currency_id(), requested, "to payment currency funds: " + convertedUsd.failure->description());
  }
  // The fee grosses the USD amount up (deposit_fee_ratio 0.009), rounded up; the fixed fee is skipped for
  // Payplay (money::providerFee, today's BasePp.cpp:73-78).
  const std::int64_t feeUsd             = money::providerFee(**providerRow.value, *convertedUsd.value, true, true);
  const std::int64_t totalUsd           = *convertedUsd.value + feeUsd;
  const Outcome<std::int64_t> baseFunds = billing_.exchange().toBase(requested, funds.currency_id());
  if (!baseFunds.ok())
  {
    return conversionFailed(billing_, context, funds.currency_id(), requested, "to base currency funds: " + baseFunds.failure->description());
  }
  const Outcome<std::int64_t> baseFee = billing_.exchange().toBase(feeUsd, billing_api::Currency::USD);
  if (!baseFee.ok())
  {
    return conversionFailed(billing_, context, billing_api::Currency::USD, feeUsd, "to base currency fee funds: " + baseFee.failure->description());
  }
  const std::string uuidText                          = context.transaction_uuid().toString();
  const boxpp::CreateResult<PayplayTopupRequest> body = PayplayTopupRequestValidator::create(PayplayTopupRequest::Fields{
    .amount            = money::decimalText(totalUsd),
    .currency          = billing_api::toStringStd(billing_api::Currency::USD),
    .external_order_id = uuidText,
    // TODO(billing): the success and the failure page are the same URL; kept. Today: PayplayPp.cpp:833-834.
    .failure_link    = settings->result_url() + uuidText,
    .successful_link = settings->result_url() + uuidText,
  });
  if (!body.model)
  {
    return Outcome<DepositStarted>::fail(internal(preparationFailed, "Payplay top-up request: " + body.error.value_or("")));
  }
  const std::string bodyText                            = jsonOf<PayplayTopupRequest, PayplayTopupRequestValidator>(*body.model);
  const boxpp::ClientResult<PayplayTopupCreated> answer = api_->createCryptoTopup(*body.model, *merchant.value);
  if (!answer.ok() || !answer.data)
  {
    // Today's depositCreationFail (PayplayPp.cpp:162-198, 205-215): its own failure row, then an error the
    // core answers as a generic 500 (the code dropped). internal() without a code: the core passes it on.
    // TODO(boxpp): today's row keeps Payplay's answer to a failed call; a ClientResult keeps only boxpp's
    // error text. Today: PayplayPp.cpp:844-856.
    const std::string error               = answer.error.value_or("no answer");
    const std::optional<Failure> recorded = recordAlone(billing_,
                                                        depositRow(context,
                                                                   billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
                                                                   billing_.exchange().baseCurrency(),
                                                                   *baseFunds.value,
                                                                   *baseFee.value,
                                                                   "",
                                                                   bodyText,
                                                                   error));
    if (recorded)
    {
      return Outcome<DepositStarted>::fail(*recorded);
    }
    return Outcome<DepositStarted>::fail(internal("failed to create Payplay deposit transaction: " + error));
  }
  const std::string answerText = jsonOf<PayplayTopupCreated, PayplayTopupCreatedValidator>(*answer.data);
  // Today BadRequestExceptions the core turns into its failure row and a 500 (PayplayPp.cpp:870-879).
  if (!answer.data->order())
  {
    return Outcome<DepositStarted>::fail(internal(preparationFailed, "missing 'order' wrapped object! response body: '" + answerText + "'"));
  }
  const PayplayTopupOrder& order = *answer.data->order();
  if (!order.acquiring_url())
  {
    return Outcome<DepositStarted>::fail(internal(preparationFailed, "no redirect url retrieved! response body: '" + answerText + "'"));
  }
  const std::optional<Failure> recorded = recordAlone(billing_,
                                                      depositRow(context,
                                                                 billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
                                                                 billing_.exchange().baseCurrency(),
                                                                 *baseFunds.value,
                                                                 *baseFee.value,
                                                                 order.order_number().value_or(""),
                                                                 bodyText,
                                                                 answerText));
  if (recorded)
  {
    return Outcome<DepositStarted>::fail(*recorded);
  }
  // TODO(billing): today any acquiring_url text goes back to the player; here one that isn't an http(s) URL
  // is left out of the answer (DepositStarted.url is a Url). Today: PayplayPp.cpp:250.
  return Outcome<DepositStarted>::of(expectValid(DepositStartedValidator::create(DepositStarted::Fields{
                                                   .transaction_uuid = context.transaction_uuid(),
                                                   .url              = billing_api::Url::create(*order.acquiring_url()).value,
                                                   .transaction_id   = std::nullopt,
                                                 }),
                                                 "DepositStarted"));
}

Outcome<ProviderAnswer> PayplayIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  const std::optional<PayplaySettings>& settings = billing_.settings().providers().payplay();
  if (!settings || !api_)
  {
    return Outcome<ProviderAnswer>::fail(
      internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "Payplay has no settings (providers.payplay)"));
  }
  const Outcome<PayplayMerchantPath> merchant = merchantOf(*settings);
  if (!merchant.ok())
  {
    return Outcome<ProviderAnswer>::fail(internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, merchant.failure->description()));
  }
  const PaymentTransactionData& original              = context.original_row();
  const std::int64_t funds                            = original.amount().value();
  const Outcome<std::vector<ProviderHintsData>> hints = storage::hintsOf(tx, payplay);
  if (!hints.ok())
  {
    return Outcome<ProviderAnswer>::fail(*hints.failure);
  }
  // The payout is in USDT, hard-coded. Today: PayplayPp.cpp:682.
  if (const std::optional<std::string> refused = currencyRefusal(*hints.value, billing_api::Currency::USDT, "withdraw"))
  {
    // TODO(billing): a withdrawal failure with a deposit code (FundsInvalidCurrency); kept. Today:
    // PayplayPp.cpp:674-686.
    return Outcome<ProviderAnswer>::fail(internal(billing_api::DepositErrorCode::FundsInvalidCurrency, *refused));
  }
  // USD → USDT is 1:1 (relabelled, money::Exchange::convert).
  const Outcome<std::int64_t> convertedUsdt = billing_.exchange().fromBaseToProvider(funds, original.currency_id(), billing_api::Currency::USDT);
  if (!convertedUsdt.ok())
  {
    // TODO(billing): today a WithdrawalConversionToPaymentProviderCurrencyFailed row (a refund) is written,
    // then InternalErrorException(DepositCurrencyConversionFailed, a deposit code) rolls it back with the
    // approval: a 500. Here nothing is written and the approval rolls back, the same end state. Today:
    // PayplayPp.cpp:688-729.
    const std::string errorText = errorJson(billing_api::toInt(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed),
                                            "to payment currency funds: " + convertedUsdt.failure->description());
    return Outcome<ProviderAnswer>::fail(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText));
  }
  const Outcome<std::optional<PaymentProviderData>> providerRow = storage::provider(tx, payplay);
  if (!providerRow.ok())
  {
    return Outcome<ProviderAnswer>::fail(*providerRow.failure);
  }
  if (!*providerRow.value)
  {
    return Outcome<ProviderAnswer>::fail(internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "no payment_provider row for Payplay"));
  }
  // withdrawal_fee_ratio 0 and the fixed fee skipped for Payplay: the fee is 0 ("Payplay's crypto net fee
  // is substracted already", BasePp.cpp:73-75).
  const std::int64_t fee       = money::providerFee(**providerRow.value, *convertedUsdt.value, false, true);
  const std::int64_t totalUsdt = *convertedUsdt.value - fee;
  // TODO(billing): the wallet isn't checked and the network is always TRC20; kept. Today: PayplayPp.cpp:888-892.
  const boxpp::CreateResult<PayplayPayoutRequest> body = PayplayPayoutRequestValidator::create(PayplayPayoutRequest::Fields{
    .amount      = money::decimalText(totalUsdt),
    .currency    = billing_api::toStringStd(billing_api::Currency::USDT),
    .external_id = original.uuid().toString(),
    .network     = billing_api::toStringStd(billing_api::PayplayNetwork::TRC20),
    .wallet      = context.request().crypto_wallet().value_or(""),
  });
  if (!body.model)
  {
    return Outcome<ProviderAnswer>::fail(
      internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "Payplay payout request: " + body.error.value_or("")));
  }
  // TODO(billing): today the payout request (the wallet) is logged at INFO (bug 13); not logged here.
  // Today: PayplayPp.cpp:907.
  const boxpp::ClientResult<PayplayPayoutCreated> answer = api_->createWithdrawal(*body.model, *merchant.value);
  if (!answer.ok() || !answer.data)
  {
    // TODO(billing): review — changed from today: a failed payout (a network error, a status other than
    // 200) wrote a WithdrawalRequestDeclinedByPaymentProvider row (a refund) and returned a JSON array
    // ["error", …] that finalizeWithdrawalApproval didn't see as an error: the refund and the approval
    // were committed and the player told the payout was requested (bug 1). Here it fails as
    // ProviderFailed and the whole approval rolls back, as today's other error path does: the withdrawal
    // stays approvable, its money pending. Today: PayplayPp.cpp:771-786, WithdrawalAPI.cpp:1441-1463.
    return Outcome<ProviderAnswer>::fail(providerFailed("failed to create Payplay withdrawal transaction: " + answer.error.value_or("no answer")));
  }
  const std::string answerText                 = jsonOf<PayplayPayoutCreated, PayplayPayoutCreatedValidator>(*answer.data);
  const PayplayPayoutTransaction* const payout = answer.data->transactions() ? boxpp::firstOf(*answer.data->transactions()) : nullptr;
  if (payout == nullptr)
  {
    // Today a BadRequestException caught as std::exception: withdrawalCreationFail's object, so the
    // approval rolls back (PayplayPp.cpp:787-789, 931-935).
    // TODO(billing): the error code is DepositPreparationFailed, a deposit code (bug 11); here the failure
    // is ProviderFailed. Today: PayplayPp.cpp:933.
    return Outcome<ProviderAnswer>::fail(
      providerFailed("failed to create Payplay withdrawal transaction: missing 'transactions' data! response body: '" + answerText + "'"));
  }
  const std::optional<billing_api::CentsOrZero> rowFee = payments::centsOrZero(fee);
  const std::optional<billing_api::CentsOrZero> noTax  = payments::centsOrZero(0);
  if (!rowFee || !noTax)
  {
    return Outcome<ProviderAnswer>::fail(internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed, "Payplay payout fee is negative"));
  }
  // Today: WithdrawalRequestApprovedByPaymentProvider of the requested amount, in USD unconverted (bug 10),
  // the USDT fee (0), the payment method of the request, no balance effect (PayplayPp.cpp:799-824).
  NewPaymentTransactionData::Fields fields     = payments::nextRowFields(original, billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider);
  fields.fee                                   = *rowFee;
  fields.country_tax                           = *noTax;
  fields.psp_id                                = payplay;
  fields.payment_provider_transaction_id       = payments::pspTxId(payout->id().value_or(""));
  fields.request_to_payment_provider           = payments::payload(jsonOf<PayplayPayoutRequest, PayplayPayoutRequestValidator>(*body.model));
  fields.payment_provider_response             = payments::payload(answerText);
  const Outcome<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return Outcome<ProviderAnswer>::fail(*row.failure);
  }
  const Outcome<PaymentTransactionData> recorded = payments::record(tx, billing_.settings(), *row.value);
  if (!recorded.ok())
  {
    return Outcome<ProviderAnswer>::fail(*recorded.failure);
  }
  return Outcome<ProviderAnswer>::of(expectValid(ProviderAnswerValidator::create(ProviderAnswer::Fields{
                                                   .answer = R"({"withdrawal_info":"withdrawal requested succesfully"})",
                                                 }),
                                                 "ProviderAnswer"));
}

} // namespace billing::providers::payplay
