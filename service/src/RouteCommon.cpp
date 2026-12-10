#include <chrono>
#include <cstdio>
#include <random>
#include <sstream>
#include <thread>

#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>
#include <boxpp/service/HttpResponse.hpp>
#include <boxpp/service/RouteCommon.hpp>
#include <nlohmann/json.hpp>

namespace boxpp::detail
{

namespace
{
// The element's JSON: what `write` writes through the JSON writer for mimeType.
nlohmann::json writeJsonValue(std::string_view mimeType, const std::function<WriteResult<>(IDataWriter&)>& write)
{
  ensureNlohmannJsonWriterRegistered();
  nlohmann::json json;
  const auto writer = AdapterRegistry::instance().createWriter(mimeType, json);
  if (!writer)
  {
    throw std::runtime_error("Serialization error: No writer registered for MIME type: " + std::string(mimeType));
  }
  const auto result = write(*writer);
  if (result.error)
  {
    throw std::runtime_error("Serialization error: " + *result.error);
  }
  return json;
}
} // namespace

std::string writeJson(std::string_view mimeType, const std::function<WriteResult<>(IDataWriter&)>& write)
{
  return writeJsonValue(mimeType, write).dump();
}

std::string writeJsonList(std::string_view mimeType, const std::uint64_t count, const std::function<WriteResult<>(std::uint64_t, IDataWriter&)>& write)
{
  auto list = nlohmann::json::array();
  for (std::uint64_t i = 0; i < count; ++i)
  {
    list.push_back(writeJsonValue(mimeType,
                                  [&write, i](IDataWriter& writer)
                                  {
                                    return write(i, writer);
                                  }));
  }
  return list.dump();
}

} // namespace boxpp::detail

std::string boxpp_thread_id_str()
{
  std::ostringstream oss;
  oss << std::this_thread::get_id();
  return oss.str();
}

std::string boxpp_generate_request_uuid()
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
  char buf[37];
  std::snprintf(buf, sizeof(buf), "%08x-%04x-%04x-%04x-%04x%08x", a, b & 0xFFFFu, c, d, e2, e1);
  return buf;
}

std::string& boxpp_thread_request_uuid()
{
  thread_local std::string s;
  return s;
}

std::string boxpp_inject_debug_data(const std::string& jsonStr, double handler_fn_ms)
{
  try
  {
    auto json = nlohmann::json::parse(jsonStr);
    if (!json.is_object())
    {
      return jsonStr; // a list response carries no debug_data
    }
    json["debug_data"] = {{"handler_fn_ms", static_cast<int64_t>(handler_fn_ms)}, {"thread_id", boxpp_thread_id_str()}};
    const auto& uuid   = boxpp_thread_request_uuid();
    if (!uuid.empty())
    {
      json["debug_data"]["request_uuid"] = uuid;
    }
    return json.dump();
  }
  catch (...)
  {
    return jsonStr;
  }
}

std::string boxpp_make_error_response(const std::string& error, double handler_fn_ms)
{
  nlohmann::json json = nlohmann::json::parse(boxpp::httpErrorJson(error));
  json["debug_data"]  = {{"handler_fn_ms", static_cast<int64_t>(handler_fn_ms)}, {"thread_id", boxpp_thread_id_str()}};
  const auto& uuid    = boxpp_thread_request_uuid();
  if (!uuid.empty())
  {
    json["debug_data"]["request_uuid"] = uuid;
  }
  return json.dump();
}
