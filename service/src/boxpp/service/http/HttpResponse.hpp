#pragma once

#include <string>

#include <pistache/http_defs.h>

namespace boxpp
{

/// What an HTTP handler answers: a status its spec declares and the body, already written.
///
/// Only an endpoint's generated `Result` makes one, through one static constructor per declared
/// status (`Result::ok(note)`, `Result::notFound("no note 7")`), so a handler can't answer a status
/// or a body its spec doesn't declare: it doesn't compile. boxpp adds only what it answers itself
/// (400, 401, 404, 500; HttpErrorJson.hpp).
class HttpResponse
{
public:
  Pistache::Http::Code code() const noexcept;

  const std::string& body() const noexcept;

  /// The body's media type; empty for a status without a body (`204: none`).
  const std::string& mime() const noexcept;

protected:
  HttpResponse(Pistache::Http::Code code, std::string body, std::string mime) noexcept;

private:
  Pistache::Http::Code code_;
  std::string body_;
  std::string mime_;
};

} // namespace boxpp
