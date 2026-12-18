#include "psps/unityfinance/UnityFinanceProcessCall.hpp"

#include "generated/cpp/models/psps/UnityFinanceRedirectValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <chrono>
#include <cstdint>

#include <boxpp/CheckedAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::unityfinance
{

namespace
{

constexpr std::int32_t found = 302;

boxpp::ServiceError preparationFailed(const std::string& detail) noexcept
{
  // TODO(billing): today's text is the exception's "UnityFinance deposit preparation error", with the detail
  // in its data (UnityFinancePp.cpp:513-522); the detail is in the text here.
  return internal(billing_api::DepositErrorCode::DepositPreparationFailed, "UnityFinance deposit preparation error: " + detail);
}

std::string dumped(const nlohmann::json& json) noexcept
{
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace

std::string processBody(const std::map<std::string, std::string>& fields, const std::string& boundary) noexcept
{
  std::string body;
  for (const auto& [key, value] : fields)
  {
    body += "--" + boundary + "\r\n" + "Content-Disposition: form-data; name=\"" + key + "\"\r\n\r\n" + value + "\r\n";
  }

  return body;
}

boxpp::ServiceResult<UnityFinanceRedirect> requestRedirectUrl(const std::shared_ptr<boxpp::HttpTransport>& transport,
                                                              const UnityFinanceSettings& settings,
                                                              const std::map<std::string, std::string>& fields) noexcept
{
  // TODO(billing): today's boundary is a function-local static read once per process (bug 11); here it is
  // the settings' each time.
  if (!transport)
  {
    return boxpp::ServiceResult<UnityFinanceRedirect>::ofError(preparationFailed("no HTTP transport"));
  }

  const std::string& requestBoundary = settings.requestBoundary();

  // TODO(billing): today certificates are not verified and redirects not followed (UnityFinancePp.cpp:462-465,
  // bug 5); boxpp's CurlTransport verifies and doesn't follow redirects either.
  const boxpp::HttpClientResponse response = transport->post(
    std::string(settings.baseUrl().value()), processBody(fields, requestBoundary), "multipart/form-data; boundary=" + requestBoundary, {}, settings.timeout());

  // TODO(boxpp): HttpClientResponse has no headers today; `headers` (lower-cased names) is requested in
  // docs/requests/unityfinance-interkassa.md. TODO(billing): review — changed from today: today's lookup of
  // "location" was case-sensitive on the names as received (bug 6); here the names are lower-cased.
  const std::map<std::string, std::string>& headers = response.headers;
  const nlohmann::json answer{
    {"body", response.body},
    {"headers", headers},
  };

  if (response.statusCode == 0)
  {
    return boxpp::ServiceResult<UnityFinanceRedirect>::ofError(preparationFailed("no answer: " + response.body));
  }

  if (response.statusCode != found)
  {
    // TODO(billing): today's text names the reason phrase too, which the transport doesn't give.
    return boxpp::ServiceResult<UnityFinanceRedirect>::ofError(
      preparationFailed("response code: '" + std::to_string(response.statusCode) + "', reason: '', response body: '" + response.body + "'"));
  }

  const std::string* const location = boxpp::valueAt(headers, std::string("location"));
  if (location == nullptr)
  {
    return boxpp::ServiceResult<UnityFinanceRedirect>::ofError(preparationFailed("missing or invalid 'location' header! response code: '" +
                                                                                 std::to_string(response.statusCode) + "', reason: '', response body: '" +
                                                                                 response.body + "', headers: '" + dumped(nlohmann::json(headers)) + "'"));
  }

  return boxpp::ServiceResult<UnityFinanceRedirect>::of(expectValid(UnityFinanceRedirectValidator::create({
                                                                      .location = *location,
                                                                      .answer   = dumped(answer),
                                                                    }),
                                                                    "UnityFinanceRedirect"));
}

} // namespace billing::psps::unityfinance
