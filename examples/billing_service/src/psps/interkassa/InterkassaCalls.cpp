#include "psps/interkassa/InterkassaCalls.hpp"

#include "generated/cpp/enums/InterkassaResultCode.hpp"
#include "generated/cpp/enums/InterkassaResultCodeConversions.hpp"
#include "generated/cpp/enums/InterkassaResultMessage.hpp"
#include "generated/cpp/enums/InterkassaResultMessageConversions.hpp"
#include "generated/cpp/models/psps/InterkassaPaymentAnswerValidator.hpp"
#include "generated/cpp/models/psps/InterkassaRedirectValidator.hpp"
#include "generated/cpp/models/psps/InterkassaWithdrawAnswerValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "psps/transport/FormEncoding.hpp"

#include <chrono>
#include <cstdint>

#include <nlohmann/json.hpp>

namespace billing::psps::interkassa
{

namespace
{

constexpr std::int32_t httpOk         = 200;
constexpr std::int32_t firstHttpError = 400;
constexpr std::string_view formType   = "application/x-www-form-urlencoded";

boxpp::ServiceError preparationFailed(const std::string& text) noexcept
{
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, text);
}

/// The headers every call had today: the generated client's accept.
std::map<std::string, std::string> withAccept(std::map<std::string, std::string> headers) noexcept
{
  headers.insert_or_assign("accept", "application/json");
  return headers;
}

} // namespace

boxpp::ServiceResult<InterkassaRedirect> requestPaymentForm(const std::shared_ptr<boxpp::HttpTransport>& transport,
                                                            const InterkassaSettings& settings,
                                                            const std::map<std::string, std::string>& fields) noexcept
{
  if (!transport)
  {
    return boxpp::ServiceResult<InterkassaRedirect>::ofError(preparationFailed("no HTTP transport"));
  }

  // Today's callApi was told multipart/form-data but, with no file, sent the fields form-urlencoded
  // (interkassa.md §2, ApiClient.cpp:117-160).
  const boxpp::HttpClientResponse response =
    transport->post(std::string(settings.depositApiAddress().value()), billing::encodeForm(fields), std::string(formType), withAccept({}), settings.timeout());

  if (response.statusCode != httpOk)
  {
    // TODO(billing): today's text names the reason phrase, which the transport doesn't give; the status and
    // the body are named here.
    return boxpp::ServiceResult<InterkassaRedirect>::ofError(preparationFailed(
      "Interkassa deposit preparation error: error while creating Interkassa deposit URL: HTTP " + std::to_string(response.statusCode) + " " + response.body));
  }

  const nlohmann::json body = nlohmann::json::parse(response.body, nullptr, false);
  if (body.is_discarded())
  {
    return boxpp::ServiceResult<InterkassaRedirect>::ofError(
      preparationFailed("Interkassa deposit preparation error: the answer is not JSON: " + response.body));
  }

  const boxpp::CreateResult<InterkassaPaymentAnswer> modelOfJson = getModelOfJson<InterkassaPaymentAnswer, InterkassaPaymentAnswerValidator>(response.body);
  if (!modelOfJson.model)
  {
    // TODO(billing): today a field of another JSON type threw nlohmann's type_error (still a 500
    // DepositPreparationFailed, with nlohmann's text).
    return boxpp::ServiceResult<InterkassaRedirect>::ofError(preparationFailed("Interkassa deposit preparation error: " + modelOfJson.error.value_or("")));
  }

  const std::int64_t code   = modelOfJson.model->resultCode().value_or(-1);
  const std::string message = modelOfJson.model->resultMsg().value_or("");

  const bool succeeded = message == billing_api::toStringStd(billing_api::InterkassaResultMessage::Success) &&
                         code == static_cast<std::int64_t>(billing_api::toInt(billing_api::InterkassaResultCode::Success));

  if (!succeeded)
  {
    return boxpp::ServiceResult<InterkassaRedirect>::ofError(
      preparationFailed("Failed to generate payment redirect URL. Code: " + std::to_string(code) + ". Message: " + message));
  }

  const std::optional<InterkassaPaymentResult>& resultData = modelOfJson.model->resultData();
  const std::optional<std::string> action                  = resultData && resultData->paymentForm() ? resultData->paymentForm()->action() : std::nullopt;
  if (!action)
  {
    // TODO(billing): today nlohmann threw converting the missing action (a 500 DepositPreparationFailed
    // with nlohmann's text).
    return boxpp::ServiceResult<InterkassaRedirect>::ofError(preparationFailed("Interkassa deposit preparation error: no resultData.paymentForm.action"));
  }

  return boxpp::ServiceResult<InterkassaRedirect>::of(expectValid(InterkassaRedirectValidator::create({
                                                                    .action = *action,
                                                                    .answer = body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                                                                  }),
                                                                  "InterkassaRedirect"));
}

boxpp::ServiceResult<InterkassaWithdrawAnswer> postWithdrawal(const std::shared_ptr<boxpp::HttpTransport>& transport,
                                                              const InterkassaSettings& settings,
                                                              const std::map<std::string, std::string>& form,
                                                              const std::map<std::string, std::string>& headers) noexcept
{
  if (!transport)
  {
    return boxpp::ServiceResult<InterkassaWithdrawAnswer>::ofError(internal("no HTTP transport"));
  }

  // TODO(billing): the base already ends in /v1/withdraw in today's template, so the path doubles (bug B4);
  // kept: check the production value before going live.
  const boxpp::HttpClientResponse response = transport->post(std::string(settings.withdrawalApiAddress().value()) + "/v1/withdraw",
                                                             billing::encodeForm(form),
                                                             std::string(formType),
                                                             withAccept(headers),
                                                             settings.timeout());

  if (response.statusCode == 0 || response.statusCode >= firstHttpError)
  {
    return boxpp::ServiceResult<InterkassaWithdrawAnswer>::ofError(
      internal("error calling requestInterkassaWithdrawal: HTTP " + std::to_string(response.statusCode) + " " + response.body));
  }

  const boxpp::CreateResult<InterkassaWithdrawAnswer> modelOfJson = getModelOfJson<InterkassaWithdrawAnswer, InterkassaWithdrawAnswerValidator>(response.body);
  if (!modelOfJson.model)
  {
    return boxpp::ServiceResult<InterkassaWithdrawAnswer>::ofError(internal("error calling requestInterkassaWithdrawal: " + modelOfJson.error.value_or("")));
  }

  return boxpp::ServiceResult<InterkassaWithdrawAnswer>::of(*modelOfJson.model);
}

} // namespace billing::psps::interkassa
