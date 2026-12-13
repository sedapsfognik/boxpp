#include <boxpp/service/http/HttpResponse.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

// boxpp's error body, `json::Error` in a spec: {"error": "<message>", "code": "<machine code>"}, the
// code only when there is one. Every error boxpp answers by itself (400 invalid input, 401, 404 no
// route, 500) has this body, and so has every declared `<status>: json::Error`.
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

void sendHttp(Pistache::Http::ResponseWriter& res, const Pistache::Http::Code code, const std::string& body, const std::string& mime) noexcept
{
  try // nothrow: Pistache
  {
    if (mime.empty())
    {
      res.send(code);
    }
    else
    {
      res.send(code, body, Pistache::Http::Mime::MediaType::fromString(mime));
    }
  }
  catch (const std::exception& e)
  {
    spdlog::error("[http] sending the {} response failed: {}", static_cast<std::int32_t>(code), e.what());
  }
}

// Sends one of boxpp's own errors as a JSON Error.
void sendHttpError(Pistache::Http::ResponseWriter& res, const Pistache::Http::Code code, const std::string& message) noexcept
{
  sendHttp(res, code, httpErrorJson(message), "application/json");
}

} // namespace boxpp
