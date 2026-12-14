#include "billing/providers/interkassa/InterkassaCalls.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/transport/FormEncoding.hpp"
#include "generated/cpp/enums/InterkassaResultCode.hpp"
#include "generated/cpp/enums/InterkassaResultCodeConversions.hpp"
#include "generated/cpp/enums/InterkassaResultMessage.hpp"
#include "generated/cpp/enums/InterkassaResultMessageConversions.hpp"
#include "generated/cpp/models/providers/InterkassaPaymentAnswerValidator.hpp"
#include "generated/cpp/models/providers/InterkassaRedirectValidator.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawAnswerValidator.hpp"

#include <chrono>
#include <cstdint>

#include <nlohmann/json.hpp>

namespace billing::providers::interkassa
{

namespace
{

constexpr std::int32_t httpOk         = 200;
constexpr std::int32_t firstHttpError = 400;
constexpr std::string_view formType   = "application/x-www-form-urlencoded";

Failure preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

/// The headers every call had today: the generated client's Accept.
std::map<std::string, std::string> withAccept(std::map<std::string, std::string> headers) noexcept
{
  headers.insert_or_assign("Accept", "application/json");
  return headers;
}

} // namespace

Outcome<InterkassaRedirect> requestPaymentForm(const std::shared_ptr<boxpp::HttpTransport>& transport,
                                               const InterkassaSettings& settings,
                                               const std::map<std::string, std::string>& fields) noexcept
{
  if (!transport)
  {
    return Outcome<InterkassaRedirect>::fail(preparationFailed("no HTTP transport"));
  }
  // Today's callApi was told multipart/form-data but, with no file, sent the fields form-urlencoded
  // (interkassa.md §2, ApiClient.cpp:117-160).
  const boxpp::HttpClientResponse response = transport->post(std::string(settings.deposit_api_address().value()),
                                                             billing::encodeForm(fields),
                                                             std::string(formType),
                                                             withAccept({}),
                                                             std::chrono::milliseconds(settings.timeout_ms()));
  if (response.statusCode != httpOk)
  {
    // TODO(billing): today's text names the reason phrase, which the transport doesn't give; the status and
    // the body are named here.
    return Outcome<InterkassaRedirect>::fail(preparationFailed("Interkassa deposit preparation error: error while creating Interkassa deposit URL: HTTP " +
                                                               std::to_string(response.statusCode) + " " + response.body));
  }
  const nlohmann::json body = nlohmann::json::parse(response.body, nullptr, false);
  if (body.is_discarded())
  {
    return Outcome<InterkassaRedirect>::fail(preparationFailed("Interkassa deposit preparation error: the answer is not JSON: " + response.body));
  }
  const boxpp::CreateResult<InterkassaPaymentAnswer> answer = modelOfJson<InterkassaPaymentAnswer, InterkassaPaymentAnswerValidator>(response.body);
  if (!answer.model)
  {
    // TODO(billing): today a field of another JSON type threw nlohmann's type_error (still a 500
    // DepositPreparationFailed, with nlohmann's text).
    return Outcome<InterkassaRedirect>::fail(preparationFailed("Interkassa deposit preparation error: " + answer.error.value_or("")));
  }
  const std::int64_t code   = answer.model->resultCode().value_or(-1);
  const std::string message = answer.model->resultMsg().value_or("");
  const bool succeeded      = message == billing_api::toStringStd(billing_api::InterkassaResultMessage::Success) &&
                         code == static_cast<std::int64_t>(billing_api::toInt(billing_api::InterkassaResultCode::Success));
  if (!succeeded)
  {
    return Outcome<InterkassaRedirect>::fail(
      preparationFailed("Failed to generate payment redirect URL. Code: " + std::to_string(code) + ". Message: " + message));
  }
  const std::optional<InterkassaPaymentResult>& result = answer.model->resultData();
  const std::optional<std::string> action              = result && result->paymentForm() ? result->paymentForm()->action() : std::nullopt;
  if (!action)
  {
    // TODO(billing): today nlohmann threw converting the missing action (a 500 DepositPreparationFailed
    // with nlohmann's text).
    return Outcome<InterkassaRedirect>::fail(preparationFailed("Interkassa deposit preparation error: no resultData.paymentForm.action"));
  }
  return Outcome<InterkassaRedirect>::of(expectValid(InterkassaRedirectValidator::create(InterkassaRedirect::Fields{
                                                       .action = *action,
                                                       .answer = body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                                                     }),
                                                     "InterkassaRedirect"));
}

Outcome<InterkassaWithdrawAnswer> postWithdrawal(const std::shared_ptr<boxpp::HttpTransport>& transport,
                                                 const InterkassaSettings& settings,
                                                 const std::map<std::string, std::string>& form,
                                                 const std::map<std::string, std::string>& headers) noexcept
{
  if (!transport)
  {
    return Outcome<InterkassaWithdrawAnswer>::fail(internal("no HTTP transport"));
  }
  // TODO(billing): the base already ends in /v1/withdraw in today's template, so the path doubles (bug B4);
  // kept: check the production value before going live.
  const boxpp::HttpClientResponse response = transport->post(std::string(settings.withdrawal_api_address().value()) + "/v1/withdraw",
                                                             billing::encodeForm(form),
                                                             std::string(formType),
                                                             withAccept(headers),
                                                             std::chrono::milliseconds(settings.timeout_ms()));
  if (response.statusCode == 0 || response.statusCode >= firstHttpError)
  {
    return Outcome<InterkassaWithdrawAnswer>::fail(
      internal("error calling requestInterkassaWithdrawal: HTTP " + std::to_string(response.statusCode) + " " + response.body));
  }
  const boxpp::CreateResult<InterkassaWithdrawAnswer> answer = modelOfJson<InterkassaWithdrawAnswer, InterkassaWithdrawAnswerValidator>(response.body);
  if (!answer.model)
  {
    return Outcome<InterkassaWithdrawAnswer>::fail(internal("error calling requestInterkassaWithdrawal: " + answer.error.value_or("")));
  }
  return Outcome<InterkassaWithdrawAnswer>::of(*answer.model);
}

} // namespace billing::providers::interkassa
