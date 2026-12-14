#include <exception>

#include <boxpp/service/http/HttpKeepAlive.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

void keepConnectionAlive(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept
{
  if (req.version() != Pistache::Http::Version::Http11 || req.header("connection").has_value())
  {
    return;
  }
  try // nothrow: Pistache
  {
    res.headers().remove<Pistache::Http::Header::Connection>();
    res.headers().add<Pistache::Http::Header::Connection>(Pistache::Http::ConnectionControl::KeepAlive);
  }
  catch (const std::exception& exception)
  {
    spdlog::warn("[http] keeping the connection alive failed: {}", exception.what());
  }
}

} // namespace boxpp
