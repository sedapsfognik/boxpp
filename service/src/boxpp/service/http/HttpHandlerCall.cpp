#include <cstdint>
#include <string>

#include <boxpp/service/DebugData.hpp>
#include <boxpp/service/http/HttpErrorJson.hpp>
#include <boxpp/service/http/HttpHandlerCall.hpp>
#include <boxpp/service/http/HttpLogging.hpp>
#include <boxpp/service/http/HttpSending.hpp>

namespace boxpp::detail
{

void sendHttpResult(Pistache::Http::ResponseWriter& res, const HttpResponse& result, const double handlerMilliseconds) noexcept
{
  const std::int32_t status = static_cast<std::int32_t>(result.code());
  const std::string body    = result.mime() == "application/json" ? injectDebugData(result.body(), handlerMilliseconds) : result.body();
  logHttpResponse(httpLogEnabledFor(status), status, body);
  sendHttp(res, result.code(), body, result.mime());
}

void sendHttpHandlerFailure(Pistache::Http::ResponseWriter& res, const double handlerMilliseconds) noexcept
{
  const std::string body = injectDebugData(httpErrorJson("Internal server error"), handlerMilliseconds);
  logHttpResponse(httpLogEnabledFor(500), 500, body);
  sendHttp(res, Pistache::Http::Code::Internal_Server_Error, body, "application/json");
}

} // namespace boxpp::detail
