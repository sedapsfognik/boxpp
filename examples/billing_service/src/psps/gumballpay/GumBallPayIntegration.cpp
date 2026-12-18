#include "psps/gumballpay/GumBallPayIntegration.hpp"

#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/GumBallPayAnswerTypeConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/psps/GumBallPaySaleFormAnswerValidator.hpp"
#include "generated/cpp/models/psps/GumBallPaySaleFormValidator.hpp"
#include "generated/cpp/models/psps/GumBallPaySettings.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Amounts.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/gumballpay/GumBallPayCards.hpp"
#include "psps/gumballpay/GumBallPayPaynet.hpp"
#include "psps/gumballpay/GumBallPayRows.hpp"
#include "psps/gumballpay/GumBallPaySignature.hpp"
#include "psps/transport/FormEncoding.hpp"
#include "psps/transport/FormModel.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::psps::gumballpay
{

namespace
{

// TODO(billing): test values sent in production (bug #8): the order description, and the IP sent when the
// player's X-Real-Ip is empty (anti-fraud sees a fake address); kept. Today: GumBallPayPp.cpp:155, 167.
constexpr std::string_view orderDescription = "Test Poker Deposit";
constexpr std::string_view fallbackIp       = "65.153.12.232";

// What today's provider threw: the core writes DepositLinkGenerationByPaymentProviderFailed with the text
// and answers 500 DepositPreparationFailed (DepositAPI.cpp:512-536).
boxpp::ServiceError preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

// The provider's currencies (its hints rows) must include the base currency the amount is computed in
// (GumBallPayPp.cpp:110-120). TODO(billing): today these throw InternalErrorException(FundsInvalidCurrency),
// which the generic catch answers as DepositPreparationFailed; kept.
std::optional<boxpp::ServiceError> baseCurrencyOffered(const BillingService& billing, billing_api::Currency base) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = billing.getStorage().getHintsOf(billing_api::PspId::GumBallPay);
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
      internal("GumBallPay: no DepositRequestedByPlayer row " + std::to_string(context.requested_row_id().value())));
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(**rowById.value);
}

// A conversion failure: its row in its own transaction, then the boxpp::ServiceError today's {"error": {16, …}} answer
// became (a 500 from the core, DepositAPI.cpp:188-200).
boxpp::ServiceError conversionFailed(const BillingService& billing, const DepositContext& context, const Funds& funds, const std::string& errorText) noexcept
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
                                     funds.money_type_id(),
                                     funds.currency_id(),
                                     funds.amount().value(),
                                     request ? std::optional<std::string>(request->value()) : std::nullopt,
                                     errorText,
                                     std::nullopt);
    });

  return written.ok() ? internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText) : *written.error;
}

// The sale form's `cardrefid`: a verified card with the mask of the 16-digit number the player sent, if any.
boxpp::ServiceResult<std::optional<std::string>> getCardReference(const BillingService& billing, const DepositContext& context) noexcept
{
  const std::optional<billing_api::CardNumber>& cardNumber = context.request().card_number();
  const std::optional<std::string> mask                    = cardNumber ? getCardMask(cardNumber->value()) : std::nullopt;
  if (!mask)
  {
    return boxpp::ServiceResult<std::optional<std::string>>::of(std::nullopt);
  }

  const std::string cardMask = *mask;
  return billing.getStorage().read<std::optional<std::string>>(
    [&context, &cardMask](BillingTx& tx)
    {
      return getCardRefId(tx, context.profile().player_id(), cardMask);
    });
}

// "YYYY-MM-DD" as Paynet's birthday, "YYYYMMDD" (today's date::format("%Y%m%d", dob)).
std::string getBirthday(const std::string& date) noexcept
{
  std::string digits = date;
  digits.erase(std::remove(digits.begin(), digits.end(), '-'), digits.end());
  return digits;
}

// The form's fields, by name: sent in this (alphabetical) order, as today's std::map.
std::map<std::string, std::string> getSaleFormFields(const GumBallPaySaleForm& form) noexcept
{
  std::map<std::string, std::string> fields{
    {"address1", form.address1()},
    {"amount", form.amount()},
    {"birthday", form.birthday()},
    {"city", form.city()},
    {"client_orderid", form.client_orderid().value()},
    {"control", form.control()},
    {"country", form.country()},
    {"currency", form.currency()},
    {"email", form.email()},
    {"first_name", form.first_name()},
    {"ipaddress", form.ipaddress()},
    {"last_name", form.last_name()},
    {"merchant_control", form.merchant_control()},
    {"order_desc", form.order_desc()},
    {"phone", form.phone()},
    {"redirect_fail_url", form.redirect_fail_url()},
    {"redirect_success_url", form.redirect_success_url()},
    {"zip_code", form.zip_code()},
  };

  if (form.cardrefid())
  {
    fields.insert_or_assign("cardrefid", *form.cardrefid());
  }

  return fields;
}

// The sale form: the player's data (today read from account_service's tables, GumBallPayPp.cpp:134-181),
// the amount and its control.
boxpp::ServiceResult<GumBallPaySaleForm>
getSaleForm(const GumBallPaySettings& settings, const DepositContext& context, std::int64_t convertedCents, const std::optional<std::string>& cardRef) noexcept
{
  const BillingPlayerProfile& profile = context.profile();
  // TODO(billing): today `player.dob.value()` on a NULL date of birth and `result.front()` on a player with
  // no registration IP track threw (bug #7); here they refuse the deposit. TODO(account_service): the profile
  // fields below don't exist yet (docs/requests/monofop-gumballpay.md).
  if (!profile.date_of_birth())
  {
    return boxpp::ServiceResult<GumBallPaySaleForm>::ofError(preparationFailed("GumBallPay: the player has no date of birth"));
  }

  if (!profile.registration_country_code())
  {
    return boxpp::ServiceResult<GumBallPaySaleForm>::ofError(preparationFailed("GumBallPay: no country for the player's registration IP"));
  }

  // TODO(billing): today a player without an e-mail or a phone sends "" (left joins, no check); kept.
  const std::string email         = profile.email() ? std::string(profile.email()->value()) : std::string();
  const std::string clientOrderId = context.transaction_uuid().value();
  // TODO(billing): the merchant control key itself is sent as merchant_control, a field Paynet doesn't define
  // (bug #4), and is the last part of the control; kept.
  const std::optional<std::string> saleFormControl = getSaleFormControl(settings.group_id(), clientOrderId, convertedCents, email, settings.control_key());
  if (!saleFormControl)
  {
    return boxpp::ServiceResult<GumBallPaySaleForm>::ofError(preparationFailed("GumBallPay: SHA-1 failed"));
  }

  const std::optional<billing_api::IpAddress>& ip = context.request().customer_ip();

  const boxpp::CreateResult<GumBallPaySaleForm> form = GumBallPaySaleFormValidator::create({
    .address1       = profile.address1().value_or(""),
    .amount         = money::getDecimalText(convertedCents),
    .birthday       = getBirthday(profile.date_of_birth()->value()),
    .cardrefid      = cardRef,
    .city           = profile.city().value_or(""),
    .client_orderid = context.transaction_uuid(),
    .control        = *saleFormControl,
    .country        = *profile.registration_country_code(),
    // TODO(billing): the amount is in the base currency (USD) but the currency sent is this setting (EUR by
    // default), so 10 USD requested is charged 10 EUR (bug #3); kept. Today: GumBallPayPp.cpp:151, 164-166.
    .currency             = settings.currency(),
    .email                = email,
    .first_name           = profile.first_name().value_or(""),
    .ipaddress            = ip ? std::string(ip->value()) : std::string(fallbackIp),
    .last_name            = profile.second_name().value_or(""),
    .merchant_control     = settings.control_key(),
    .order_desc           = std::string(orderDescription),
    .phone                = profile.phone().value_or(""),
    .redirect_fail_url    = std::string(settings.fail_url().value()),
    .redirect_success_url = std::string(settings.success_url().value()),
    .zip_code             = profile.zip().value_or(""),
  });

  if (!form.model)
  {
    return boxpp::ServiceResult<GumBallPaySaleForm>::ofError(preparationFailed("GumBallPay sale form: " + form.error.value_or("refused")));
  }

  return boxpp::ServiceResult<GumBallPaySaleForm>::of(*form.model);
}

// The sale form posted, its answer read: the page to send the player to and Paynet's order id.
boxpp::ServiceResult<GumBallPaySaleFormAnswer>
postSaleForm(const BillingService& billing, const GumBallPaySettings& settings, const GumBallPaySaleForm& form) noexcept
{
  const boxpp::ServiceResult<boxpp::HttpClientResponse> response = postForm(billing, settings, "sale-form", getSaleFormFields(form));
  if (!response.ok())
  {
    return boxpp::ServiceResult<GumBallPaySaleFormAnswer>::ofError(preparationFailed("gumBallPay deposit error: " + response.error->message()));
  }

  if (response.value->statusCode >= 400)
  {
    return boxpp::ServiceResult<GumBallPaySaleFormAnswer>::ofError(
      preparationFailed("gumBallPay deposit error: error calling requestGumBallPayDeposit: HTTP " + std::to_string(response.value->statusCode)));
  }

  const boxpp::ServiceResult<std::map<std::string, std::string>> fields = parseAnswer(response.value->body);
  if (!fields.ok())
  {
    // Today DepositFailToParseStatusResponse, thrown outside the call's try: the generic catch answers it as
    // DepositPreparationFailed, the pair as its text.
    return boxpp::ServiceResult<GumBallPaySaleFormAnswer>::ofError(preparationFailed(fields.error->message()));
  }

  const boxpp::CreateResult<GumBallPaySaleFormAnswer> formModel =
    getFormModel<GumBallPaySaleFormAnswer, GumBallPaySaleFormAnswerValidator>(getModelKeys(*fields.value));

  if (!formModel.model)
  {
    return boxpp::ServiceResult<GumBallPaySaleFormAnswer>::ofError(preparationFailed("gumBallPay deposit error: " + formModel.error.value_or("not an answer")));
  }

  if (formModel.model->type().value_or("") != billing_api::toStringStd(billing_api::GumBallPayAnswerType::AsyncFormResponse))
  {
    return boxpp::ServiceResult<GumBallPaySaleFormAnswer>::ofError(preparationFailed(form.client_orderid().value() +
                                                                                     ", error code: " + formModel.model->error_code().value_or("") +
                                                                                     ", error message: " + formModel.model->error_message().value_or("")));
  }

  return boxpp::ServiceResult<GumBallPaySaleFormAnswer>::of(*formModel.model);
}

} // namespace

GumBallPayIntegration::GumBallPayIntegration(BillingService& billing) noexcept : billing_(billing)
{
}

billing_api::PspId GumBallPayIntegration::getPsp() const noexcept
{
  return billing_api::PspId::GumBallPay;
}

boxpp::ServiceResult<DepositStarted> GumBallPayIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const std::optional<GumBallPaySettings>& settings = billing_.getSettings().psps().gumballpay();
  if (!settings)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("GumBallPay is not configured"));
  }

  if (!context.request().customer_ip() && billing_.getSettings().require_real_ip())
  {
    // TODO(billing): today a BadRequestException(DepositEmptyXRealIp) thrown inside the provider, which the
    // generic catch turns into a 500 DepositPreparationFailed; kept. Today: GumBallPayPp.cpp:63-66.
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("X-Real-Ip is empty"));
  }

  // The player's card_number: today stored in full on the deposit's first row (DepositAPI.cpp:387, bug #2);
  // the core now keeps it masked (its review TODO, src/service/RequestDeposit.cpp, BillingService::getKeptRequest). Here the
  // number is only turned into its mask, never stored or logged.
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
    return boxpp::ServiceResult<DepositStarted>::ofError(
      conversionFailed(billing_, context, requested, "to payment currency funds: " + fromBaseToPsp.error->message()));
  }

  // No fee for GumBallPay (today none is computed).
  const boxpp::ServiceResult<std::optional<std::string>> cardReference = getCardReference(billing_, context);
  if (!cardReference.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed(cardReference.error->message()));
  }

  const boxpp::ServiceResult<GumBallPaySaleForm> saleForm = getSaleForm(*settings, context, *fromBaseToPsp.value, *cardReference.value);
  if (!saleForm.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*saleForm.error);
  }

  const boxpp::ServiceResult<GumBallPaySaleFormAnswer> answer = postSaleForm(billing_, *settings, *saleForm.value);
  if (!answer.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*answer.error);
  }

  // redirect-url comes percent-encoded: decoded once ('+' kept), as today's web::uri::decode.
  const std::string redirect                          = percentDecode(answer.value->redirect_url().value_or(""), false);
  const std::optional<billing_api::Url> page          = billing_api::Url::create(redirect).value;
  const std::optional<billing_api::Cents> linkAmount  = payments::getCents(*fromBaseToPsp.value);
  const std::optional<billing_api::CentsOrZero> noFee = payments::getCentsOrZero(0);
  if (!page)
  {
    // TODO(billing): today any text (an empty one too) is sent to the player; here it must be an http(s) URL.
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("gumBallPay deposit error: redirect-url is not a URL"));
  }

  if (!linkAmount || !noFee)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(preparationFailed("GumBallPay: a converted amount breaks its type"));
  }

  const std::string paynetOrderId = answer.value->paynet_order_id().value_or("");

  const boxpp::ServiceResult<PaymentTransactionData> linked = billing_.getStorage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> requestedRow = getRequestedRow(tx, context);
      if (!requestedRow.ok())
      {
        return requestedRow;
      }

      // The row being built: the request's fields with the link's.
      NewPaymentTransactionData::Fields fields =
        payments::getNextRowFields(*requestedRow.value, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);

      fields.currency_id = baseCurrency;
      fields.amount      = *linkAmount;
      fields.fee         = *noFee;
      // TODO(billing): today a missing paynet-order-id is stored as ""; here no provider id.
      fields.psp_transaction_id = payments::getPspTxId(paynetOrderId);
      // TODO(billing): the redirect URL is stored as the request and Paynet's answer is not stored (bug #18);
      // kept. Today: GumBallPayPp.cpp:236-250.
      fields.request_to_psp                                     = payments::getPayload(redirect);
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
                                                                .url              = *page,
                                                                .transaction_id   = std::nullopt,
                                                              }),
                                                              "DepositStarted"));
}

} // namespace billing::psps::gumballpay
