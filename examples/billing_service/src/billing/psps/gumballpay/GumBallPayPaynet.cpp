#include "billing/psps/gumballpay/GumBallPayPaynet.hpp"

#include "BillingService.hpp"
#include "billing/core/ServiceErrors.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <memory>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/client/HttpTransport.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::gumballpay
{

namespace
{

bool isSpace(char character) noexcept
{
  return std::isspace(static_cast<std::uint8_t>(character)) != 0;
}

} // namespace

boxpp::ServiceResult<boxpp::HttpClientResponse> postForm(const BillingService& billing,
                                                         const GumBallPaySettings& settings,
                                                         std::string_view operation,
                                                         const std::map<std::string, std::string>& fields) noexcept
{
  const std::shared_ptr<boxpp::HttpTransport>& transport = billing.clientTransport();
  if (!transport)
  {
    return boxpp::ServiceResult<boxpp::HttpClientResponse>::ofError(internal("GumBallPay: no HTTP transport"));
  }

  const std::string url                    = std::string(settings.base_url().value()) + "/" + std::string(operation) + "/group/" + settings.group_id();
  const boxpp::HttpClientResponse response = transport->post(url,
                                                             multipartBody(fields, multipartBoundary),
                                                             "multipart/form-data; boundary=" + std::string(multipartBoundary),
                                                             std::map<std::string, std::string>{},
                                                             settings.timeout());
  if (response.statusCode == 0)
  {
    return boxpp::ServiceResult<boxpp::HttpClientResponse>::ofError(internal("GumBallPay " + std::string(operation) + ": no answer"));
  }

  return boxpp::ServiceResult<boxpp::HttpClientResponse>::of(response);
}

std::string multipartBody(const std::map<std::string, std::string>& fields, std::string_view boundary) noexcept
{
  std::string body;
  for (const auto& [name, value] : fields)
  {
    body += "--" + std::string(boundary) + "\r\n";
    body += "Content-Disposition: form-data; name=\"" + name + "\"\r\n\r\n";
    body += value + "\r\n";
  }

  body += "--" + std::string(boundary) + "--\r\n";
  return body;
}

boxpp::ServiceResult<std::map<std::string, std::string>> parseAnswer(std::string_view text) noexcept
{
  std::string compact(text);
  compact.erase(std::remove_if(compact.begin(), compact.end(), isSpace), compact.end());
  std::map<std::string, std::string> fields;
  std::uint64_t start = 0;
  while (start <= compact.size())
  {
    const std::uint64_t ampersand = compact.find('&', start);
    const std::uint64_t end       = ampersand == std::string::npos ? compact.size() : ampersand;
    const std::string_view pair   = boxpp::slice(compact, start, end - start);
    const std::uint64_t equals    = pair.find('=');
    if (equals == std::string_view::npos)
    {
      return boxpp::ServiceResult<std::map<std::string, std::string>>::ofError(
        internal(billing_api::DepositErrorCode::DepositFailToParseStatusResponse, std::string(pair)));
    }

    fields.insert_or_assign(std::string(boxpp::slice(pair, 0, equals)), std::string(boxpp::slice(pair, equals + 1)));
    if (ampersand == std::string::npos)
    {
      break;
    }

    start = ampersand + 1;
  }

  return boxpp::ServiceResult<std::map<std::string, std::string>>::of(fields);
}

std::map<std::string, std::string> modelKeys(const std::map<std::string, std::string>& answer) noexcept
{
  std::map<std::string, std::string> fields;
  for (const auto& [key, value] : answer)
  {
    std::string name = key;
    std::replace(name.begin(), name.end(), '-', '_');
    fields.insert_or_assign(name, value);
  }

  return fields;
}

std::string answerJson(const std::map<std::string, std::string>& answer) noexcept
{
  const nlohmann::json object(answer);
  return object.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace billing::psps::gumballpay
