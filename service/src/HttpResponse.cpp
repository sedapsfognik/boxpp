#include <boxpp/service/HttpResponse.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

// boxpp's error body, `json::Error` in a spec: {"error": "<message>", "code": "<machine code>"}, the
// code only when there is one. Every error boxpp answers by itself (400 invalid input, 401, 404 no
// route, 500) has this body, and so has every declared `<status>: json::Error`.
std::string httpErrorJson(const std::string& error, const std::optional<std::string>& code)
{
  nlohmann::json json = {
    {"error", error},
  };
  if (code)
  {
    json["code"] = *code;
  }
  // The message may quote a client's value: invalid UTF-8 is replaced, never thrown.
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// Sends one of boxpp's own errors as a JSON Error.
void sendHttpError(Pistache::Http::ResponseWriter& res, Pistache::Http::Code code, const std::string& message)
{
  res.send(code, httpErrorJson(message), Pistache::Http::Mime::MediaType::fromString("application/json"));
}

} // namespace boxpp
