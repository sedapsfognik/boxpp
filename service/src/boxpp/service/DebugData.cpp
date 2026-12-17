#include <cstdint>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

#include <boxpp/service/DebugData.hpp>
#include <boxpp/service/RequestUuid.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

namespace
{

/// The current thread's id as a decimal string.
std::string threadIdText() noexcept
{
  std::ostringstream text;
  text << std::this_thread::get_id();
  return text.str();
}

} // namespace

std::string injectDebugData(const std::string& json, const double handlerMilliseconds) noexcept
{
  nlohmann::json response = nlohmann::json::parse(json, nullptr, /*allow_exceptions=*/false);
  if (!response.is_object())
  {
    return json; // not JSON, or a list response: no debug_data
  }

  nlohmann::json debugData = {
    {"handler_fn_ms", static_cast<std::int64_t>(handlerMilliseconds)},
    {"thread_id", threadIdText()},
  };

  const std::string& requestUuid = threadRequestUuid();
  if (!requestUuid.empty())
  {
    debugData.emplace("request_uuid", requestUuid);
  }

  response.erase("debug_data");
  response.emplace("debug_data", std::move(debugData));
  // The request UUID is the client's X-Request-Id: invalid UTF-8 is replaced, never thrown.
  return response.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace boxpp
