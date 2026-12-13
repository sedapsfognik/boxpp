#include <cstdint>
#include <exception>
#include <string>

#include <boxpp/service/http/HttpErrorJson.hpp>
#include <boxpp/service/http/HttpSending.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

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
  catch (const std::exception& exception)
  {
    spdlog::error("[http] sending the {} response failed: {}", static_cast<std::int32_t>(code), exception.what());
  }
}

void sendHttpError(Pistache::Http::ResponseWriter& res, const Pistache::Http::Code code, const std::string& message) noexcept
{
  sendHttp(res, code, httpErrorJson(message), "application/json");
}

} // namespace boxpp
