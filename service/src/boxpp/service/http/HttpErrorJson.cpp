#include <optional>
#include <string>

#include <boxpp/service/http/HttpErrorJson.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

std::string httpErrorJson(const std::string& error, const std::optional<std::string>& code) noexcept
{
  nlohmann::json json = {
    {"error", error},
  };

  if (code)
  {
    json.emplace("code", *code);
  }

  // The message may quote a client's value: invalid UTF-8 is replaced, never thrown.
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace boxpp
