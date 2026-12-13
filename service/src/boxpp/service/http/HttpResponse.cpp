#include <string>
#include <utility>

#include <boxpp/service/http/HttpResponse.hpp>

namespace boxpp
{

Pistache::Http::Code HttpResponse::code() const noexcept
{
  return code_;
}

const std::string& HttpResponse::body() const noexcept
{
  return body_;
}

const std::string& HttpResponse::mime() const noexcept
{
  return mime_;
}

HttpResponse::HttpResponse(const Pistache::Http::Code code, std::string body, std::string mime) noexcept
  : code_(code)
  , body_(std::move(body))
  , mime_(std::move(mime))
{
}

} // namespace boxpp
