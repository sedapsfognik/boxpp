#include "logic/withdrawals/StoredRequest.hpp"

#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestValidator.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <optional>

#include <nlohmann/json.hpp>

namespace billing::withdrawals
{

namespace
{

// `request.value(key, "")` without its throw: a key that isn't a string reads as absent, and so does "".
std::optional<std::string> getTextAt(const nlohmann::json& request, const std::string& key) noexcept
{
  const nlohmann::json::const_iterator value = request.find(key);
  if (value == request.end())
  {
    return std::nullopt;
  }

  const std::string* text = value->get_ptr<const std::string*>();
  return text && !text->empty() ? std::optional<std::string>(*text) : std::nullopt;
}

template<typename Strong>
std::optional<Strong> getStrongAt(const nlohmann::json& request, const std::string& key) noexcept
{
  const std::optional<std::string> textAt = getTextAt(request, key);
  return textAt ? Strong::create(*textAt).value : std::nullopt;
}

// Today's form: the raw V2 body with "X-Real-Ip" and the resolved "iban" and "card_number".
boxpp::ServiceResult<WithdrawalRequest> requestOfTodaysForm(const PaymentTransactionData& original, const std::string& stored) noexcept
{
  const nlohmann::json request = nlohmann::json::parse(stored, nullptr, false);
  if (request.is_discarded() || !request.is_object())
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(internal("withdrawal " + original.uuid().value() + ": its stored request is not JSON"));
  }

  const std::optional<billing_api::PositiveCents> amount = billing_api::PositiveCents::create(original.amount().value()).value;
  if (!amount)
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(internal("withdrawal " + original.uuid().value() + ": its amount is not positive"));
  }

  const boxpp::CreateResult<Funds> funds = FundsValidator::create({
    .moneyTypeId = original.moneyTypeId(),
    .currencyId  = original.currencyId(),
    .amount      = *amount,
  });

  if (!funds.model)
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(internal("withdrawal funds: " + funds.error.value_or("")));
  }

  const boxpp::CreateResult<WithdrawalRequest> made = WithdrawalRequestValidator::create({
    .funds           = *funds.model,
    .pspId           = original.pspId(),
    .paymentMethodId = original.playerPaymentMethodId(),
    .cardNumber      = getTextAt(request, "card_number"),
    .iban            = getStrongAt<billing_api::PaymentAccount>(request, "iban"),
    .cardHolderName  = getTextAt(request, "card_holder_name"),
    .phoneNumber     = getTextAt(request, "phone_number"),
    .cryptoWallet    = getTextAt(request, "crypto_wallet"),
    .pix             = getTextAt(request, "pix"),
    .documentId      = getTextAt(request, "document_id"),
    .cbuCvu          = getTextAt(request, "cbu_cvu"),
    .customerIp      = getStrongAt<billing_api::IpAddress>(request, "X-Real-Ip"),
  });

  if (!made.model)
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(
      internal("withdrawal " + original.uuid().value() + ": its stored request: " + made.error.value_or("")));
  }

  return boxpp::ServiceResult<WithdrawalRequest>::of(*made.model);
}

} // namespace

std::string getStoredRequestJson(const WithdrawalRequest& request) noexcept
{
  return getJson<WithdrawalRequest, WithdrawalRequestValidator>(request);
}

boxpp::ServiceResult<WithdrawalRequest> requestOfRow(const PaymentTransactionData& original) noexcept
{
  if (!original.requestToPsp() || original.requestToPsp()->value().empty())
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "missing 'request_to_psp' data"));
  }

  const std::string& stored                                = original.requestToPsp()->value();
  const boxpp::CreateResult<WithdrawalRequest> modelOfJson = getModelOfJson<WithdrawalRequest, WithdrawalRequestValidator>(stored);
  if (modelOfJson.model)
  {
    return boxpp::ServiceResult<WithdrawalRequest>::of(*modelOfJson.model);
  }

  return requestOfTodaysForm(original, stored);
}

} // namespace billing::withdrawals
