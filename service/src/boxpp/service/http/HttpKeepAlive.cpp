#include <exception>

#include <boxpp/service/http/HttpKeepAlive.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

void keepConnectionAlive(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::optional<std::uint32_t>& requestsPerConnection) noexcept
{
  if (req.version() != Pistache::Http::Version::Http11)
  {
    return;
  }

  thread_local std::uint32_t answered = 0; // this worker thread's answers since it last closed one
  const bool closes                   = requestsPerConnection.has_value() && ++answered >= *requestsPerConnection;
  if (closes)
  {
    answered = 0;
  }

  if (!closes && req.header("connection").has_value())
  {
    return;
  }

  try // nothrow: Pistache
  {
    res.headers().remove<Pistache::Http::Header::Connection>();
    res.headers().add<Pistache::Http::Header::Connection>(closes ? Pistache::Http::ConnectionControl::Close : Pistache::Http::ConnectionControl::KeepAlive);
  }
  catch (const std::exception& exception)
  {
    spdlog::warn("[http] keeping the connection alive failed: {}", exception.what());
  }
}

} // namespace boxpp
