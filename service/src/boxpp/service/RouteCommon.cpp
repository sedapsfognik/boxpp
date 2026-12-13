#include <array>
#include <chrono>
#include <cstdio>
#include <random>
#include <sstream>
#include <thread>

#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriterRegistration.hpp>
#include <boxpp/service/RouteCommon.hpp>
#include <boxpp/service/http/HttpResponse.hpp>
#include <nlohmann/json.hpp>

namespace boxpp::detail
{

namespace
{
// The element's JSON: what `write` writes through the JSON writer for mimeType, or the error.
std::optional<std::string> writeJsonValue(std::string_view mimeType, const std::function<WriteResult<>(IDataWriter&)>& write, nlohmann::json& json) noexcept
{
  ensureNlohmannJsonWriterRegistered();
  const auto writer = AdapterRegistry::instance().createWriter(mimeType, json);
  if (!writer)
  {
    return "No writer registered for MIME type: " + std::string(mimeType);
  }
  return write(*writer).error;
}

WriteResult<std::string> failed(const std::string& error) noexcept
{
  return WriteResult<std::string>{"Serialization error: " + error, std::nullopt, std::nullopt};
}
} // namespace

WriteResult<std::string> writeJson(std::string_view mimeType, const std::function<WriteResult<>(IDataWriter&)>& write) noexcept
{
  nlohmann::json json;
  if (const auto error = writeJsonValue(mimeType, write, json))
  {
    return failed(*error);
  }
  return WriteResult<std::string>{std::nullopt, std::nullopt, json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)};
}

WriteResult<std::string>
writeJsonList(std::string_view mimeType, const std::uint64_t count, const std::function<WriteResult<>(std::uint64_t, IDataWriter&)>& write) noexcept
{
  auto list = nlohmann::json::array();
  for (std::uint64_t i = 0; i < count; ++i)
  {
    nlohmann::json element;
    const auto error = writeJsonValue(
      mimeType,
      [&write, i](IDataWriter& writer)
      {
        return write(i, writer);
      },
      element);
    if (error)
    {
      return failed("[" + std::to_string(i) + "] " + *error);
    }
    list.push_back(std::move(element));
  }
  return WriteResult<std::string>{std::nullopt, std::nullopt, list.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)};
}

} // namespace boxpp::detail

std::string boxpp::threadIdString() noexcept
{
  std::ostringstream oss;
  oss << std::this_thread::get_id();
  return oss.str();
}

std::string boxpp::generateRequestUuid() noexcept
{
  static thread_local std::mt19937 rng(
    []
    {
      return static_cast<std::mt19937::result_type>(std::chrono::steady_clock::now().time_since_epoch().count() ^
                                                    std::hash<std::thread::id>{}(std::this_thread::get_id()));
    }());
  std::uniform_int_distribution<uint32_t> dist;
  const auto a  = dist(rng);
  const auto b  = dist(rng);
  const auto c  = (dist(rng) & 0x0FFFu) | 0x4000u; // version 4
  const auto d  = (dist(rng) & 0x3FFFu) | 0x8000u; // variant 10xx
  const auto e1 = dist(rng);
  const auto e2 = dist(rng) & 0xFFFFu;
  std::array<char, 37> buf{};
  std::snprintf(buf.data(), buf.size(), "%08x-%04x-%04x-%04x-%04x%08x", a, b & 0xFFFFu, c, d, e2, e1);
  return std::string(buf.data());
}

std::string& boxpp::threadRequestUuid() noexcept
{
  thread_local std::string s;
  return s;
}

std::string boxpp::injectDebugData(const std::string& jsonStr, double handlerFnMs) noexcept
{
  auto json = nlohmann::json::parse(jsonStr, nullptr, /*allow_exceptions=*/false);
  if (!json.is_object())
  {
    return jsonStr; // not JSON, or a list response: no debug_data
  }
  nlohmann::json debugData = {{"handler_fn_ms", static_cast<int64_t>(handlerFnMs)}, {"thread_id", boxpp::threadIdString()}};
  const auto& uuid         = boxpp::threadRequestUuid();
  if (!uuid.empty())
  {
    debugData.emplace("request_uuid", uuid);
  }
  json.erase("debug_data"); // replaced, as before
  json.emplace("debug_data", std::move(debugData));
  // The request UUID is the client's X-Request-Id: invalid UTF-8 is replaced, never thrown.
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string boxpp::makeErrorResponse(const std::string& error, double handlerFnMs) noexcept
{
  return boxpp::injectDebugData(boxpp::httpErrorJson(error), handlerFnMs);
}
