#include "billing/withdrawals/StoredRequest.hpp"

#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestValidator.hpp"

#include <optional>

#include <nlohmann/json.hpp>

namespace billing::withdrawals
{

namespace
{

// `request.value(key, "")` without its throw: a key that isn't a string reads as absent, and so does "".
std::optional<std::string> textAt(const nlohmann::json& request, const std::string& key) noexcept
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
std::optional<Strong> strongAt(const nlohmann::json& request, const std::string& key) noexcept
{
  const std::optional<std::string> text = textAt(request, key);
  return text ? Strong::create(*text).value : std::nullopt;
}

// Today's form: the raw V2 body with "X-Real-Ip" and the resolved "iban" and "card_number".
Outcome<WithdrawalRequest> requestOfTodaysForm(const PaymentTransactionData& original, const std::string& stored) noexcept
{
  const nlohmann::json request = nlohmann::json::parse(stored, nullptr, false);
  if (request.is_discarded() || !request.is_object())
  {
    return Outcome<WithdrawalRequest>::fail(internal("withdrawal " + original.uuid().value() + ": its stored request is not JSON"));
  }
  const std::optional<billing_api::PositiveCents> amount = billing_api::PositiveCents::create(original.amount().value()).value;
  if (!amount)
  {
    return Outcome<WithdrawalRequest>::fail(internal("withdrawal " + original.uuid().value() + ": its amount is not positive"));
  }
  const boxpp::CreateResult<Funds> funds = FundsValidator::create(Funds::Fields{
    .money_type_id = original.money_type_id(),
    .currency_id   = original.currency_id(),
    .amount        = *amount,
  });
  if (!funds.model)
  {
    return Outcome<WithdrawalRequest>::fail(internal("withdrawal funds: " + funds.error.value_or("")));
  }
  const boxpp::CreateResult<WithdrawalRequest> made = WithdrawalRequestValidator::create(WithdrawalRequest::Fields{
    .player_id         = original.player_id(),
    .funds             = *funds.model,
    .psp_id            = original.psp_id(),
    .payment_method_id = original.player_payment_method_id(),
    .card_number       = textAt(request, "card_number"),
    .iban              = strongAt<billing_api::PaymentAccount>(request, "iban"),
    .card_holder_name  = textAt(request, "card_holder_name"),
    .phone_number      = textAt(request, "phone_number"),
    .crypto_wallet     = textAt(request, "crypto_wallet"),
    .pix               = textAt(request, "pix"),
    .document_id       = textAt(request, "document_id"),
    .cbu_cvu           = textAt(request, "cbu_cvu"),
    .customer_ip       = strongAt<billing_api::IpAddress>(request, "X-Real-Ip"),
  });
  if (!made.model)
  {
    return Outcome<WithdrawalRequest>::fail(internal("withdrawal " + original.uuid().value() + ": its stored request: " + made.error.value_or("")));
  }
  return Outcome<WithdrawalRequest>::of(*made.model);
}

} // namespace

std::string storedRequestJson(const WithdrawalRequest& request) noexcept
{
  return jsonOf<WithdrawalRequest, WithdrawalRequestValidator>(request);
}

Outcome<WithdrawalRequest> requestOfRow(const PaymentTransactionData& original) noexcept
{
  if (!original.request_to_payment_provider() || original.request_to_payment_provider()->value().empty())
  {
    return Outcome<WithdrawalRequest>::fail(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "missing 'request_to_payment_provider' data"));
  }
  const std::string& stored                          = original.request_to_payment_provider()->value();
  const boxpp::CreateResult<WithdrawalRequest> model = modelOfJson<WithdrawalRequest, WithdrawalRequestValidator>(stored);
  if (model.model)
  {
    return Outcome<WithdrawalRequest>::of(*model.model);
  }
  return requestOfTodaysForm(original, stored);
}

} // namespace billing::withdrawals
