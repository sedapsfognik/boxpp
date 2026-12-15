#include "billing/psps/gumballpay/GumBallPayOrders.hpp"

#include "billing/core/Failures.hpp"
#include "billing/psps/gumballpay/GumBallPayPaynet.hpp"
#include "billing/psps/gumballpay/GumBallPaySignature.hpp"
#include "billing/transport/FormModel.hpp"
#include "generated/cpp/enums/GumBallPayAnswerTypeConversions.hpp"
#include "generated/cpp/enums/GumBallPayOrderStatusConversions.hpp"
#include "generated/cpp/models/psps/GumBallPayCardRefAnswerValidator.hpp"
#include "generated/cpp/models/psps/GumBallPayOrderRequestValidator.hpp"

#include <optional>

namespace billing::psps::gumballpay
{

namespace
{

boxpp::Failure preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

// The request's fields, in the order today's std::map sends them.
boxpp::Outcome<std::map<std::string, std::string>>
orderFields(const GumBallPaySettings& settings, const boxpp::Uuid& clientOrderId, const std::string& orderId) noexcept
{
  const std::optional<std::string> control = orderControl(settings.login(), clientOrderId.value(), orderId, settings.control_key());
  if (!control)
  {
    return boxpp::Outcome<std::map<std::string, std::string>>::fail(preparationFailed("GumBallPay: SHA-1 failed"));
  }
  const boxpp::CreateResult<GumBallPayOrderRequest> request = GumBallPayOrderRequestValidator::create(GumBallPayOrderRequest::Fields{
    .client_orderid = clientOrderId,
    .control        = *control,
    .login          = settings.login(),
    .orderid        = orderId,
  });
  if (!request.model)
  {
    return boxpp::Outcome<std::map<std::string, std::string>>::fail(preparationFailed("GumBallPay order request: " + request.error.value_or("refused")));
  }
  return boxpp::Outcome<std::map<std::string, std::string>>::of(std::map<std::string, std::string>{
    {"client_orderid", request.model->client_orderid().value()},
    {"control", request.model->control()},
    {"login", request.model->login()},
    {"orderid", request.model->orderid()},
  });
}

// One order call: the form posted, a 200's answer parsed.
boxpp::Outcome<std::map<std::string, std::string>> callOrder(const BillingService& billing,
                                                             const GumBallPaySettings& settings,
                                                             std::string_view operation,
                                                             const boxpp::Uuid& clientOrderId,
                                                             const std::string& orderId) noexcept
{
  const boxpp::Outcome<std::map<std::string, std::string>> fields = orderFields(settings, clientOrderId, orderId);
  if (!fields.ok())
  {
    return fields;
  }
  const boxpp::Outcome<boxpp::HttpClientResponse> response = postForm(billing, settings, operation, *fields.value);
  if (!response.ok())
  {
    return boxpp::Outcome<std::map<std::string, std::string>>::fail(preparationFailed("gumBallPay deposit error: " + response.failure->message()));
  }
  if (response.value->statusCode != 200)
  {
    return boxpp::Outcome<std::map<std::string, std::string>>::fail(
      preparationFailed("gumBallPay deposit error: error calling " + std::string(operation) + ": HTTP " + std::to_string(response.value->statusCode)));
  }
  return parseAnswer(response.value->body);
}

} // namespace

boxpp::Outcome<std::map<std::string, std::string>>
orderStatus(const BillingService& billing, const GumBallPaySettings& settings, const boxpp::Uuid& clientOrderId, const std::string& orderId) noexcept
{
  return callOrder(billing, settings, "status", clientOrderId, orderId);
}

boxpp::Outcome<std::string>
createCardRef(const BillingService& billing, const GumBallPaySettings& settings, const boxpp::Uuid& clientOrderId, const std::string& orderId) noexcept
{
  const boxpp::Outcome<std::map<std::string, std::string>> answer = callOrder(billing, settings, "create-card-ref", clientOrderId, orderId);
  if (!answer.ok())
  {
    return boxpp::Outcome<std::string>::fail(preparationFailed("gumBallPay create-card-ref error: " + answer.failure->message()));
  }
  const boxpp::CreateResult<GumBallPayCardRefAnswer> cardRef = formModel<GumBallPayCardRefAnswer, GumBallPayCardRefAnswerValidator>(modelKeys(*answer.value));
  if (!cardRef.model)
  {
    return boxpp::Outcome<std::string>::fail(preparationFailed("gumBallPay create-card-ref error: " + cardRef.error.value_or("not an answer")));
  }
  if (cardRef.model->type().value_or("") != billing_api::toStringStd(billing_api::GumBallPayAnswerType::CreateCardRefResponse) ||
      cardRef.model->status().value_or("") != billing_api::toStringStd(billing_api::GumBallPayOrderStatus::Approved))
  {
    return boxpp::Outcome<std::string>::fail(
      preparationFailed("gumBallPay create-card-ref error: error type calling create-card-ref, error code " + cardRef.model->error_code().value_or("0")));
  }
  return boxpp::Outcome<std::string>::of(cardRef.model->card_ref_id().value_or(""));
}

} // namespace billing::psps::gumballpay
