#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/service/http/HttpLogging.hpp>
#include <boxpp/service/http/HttpRequestValidation.hpp>
#include <boxpp/service/http/HttpSending.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <string_view>

namespace boxpp::detail
{

void rejectHttpInput(Pistache::Http::ResponseWriter& res, const std::string_view part, const std::string_view loggedPart, const std::string& error) noexcept
{
  if (httpLog400Enabled())
  {
    spdlog::warn("[http] 400 {} validation: {}", loggedPart, error);
  }

  sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string(part) + " validation error: " + error);
}

void rejectHttpBody(Pistache::Http::ResponseWriter& res, const std::string& error) noexcept
{
  spdlog::warn("[http] 400 body validation failed: {}", error);
  sendHttpError(res, Pistache::Http::Code::Bad_Request, "Body validation error: " + error);
}

std::optional<std::vector<std::unique_ptr<DataReader>>> readJsonListBody(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept
{
  const nlohmann::json list = nlohmann::json::parse(req.body(), nullptr, /*allow_exceptions=*/false);
  if (list.is_discarded())
  {
    spdlog::warn("[http] 400 body is not JSON");
    sendHttpError(res, Pistache::Http::Code::Bad_Request, "Body validation error: not JSON");
    return std::nullopt;
  }

  if (!list.is_array())
  {
    spdlog::warn("[http] 400 body is not a JSON list");
    sendHttpError(res, Pistache::Http::Code::Bad_Request, "Body validation error: the body is a JSON list");
    return std::nullopt;
  }

  std::vector<std::unique_ptr<DataReader>> readers;
  readers.reserve(list.size());
  for (const nlohmann::json& element : list)
  {
    readers.push_back(std::make_unique<NlohmannJsonReader>(element));
  }

  return readers;
}

} // namespace boxpp::detail
