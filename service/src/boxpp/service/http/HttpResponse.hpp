#pragma once

#include <optional>
#include <string>
#include <utility>

#include <pistache/http.h>

namespace boxpp
{

// boxpp's error body, `json::Error` in a spec: {"error": "<message>", "code": "<machine code>"}, the
// code only when there is one. Every error boxpp answers by itself (400 invalid input, 401, 404 no
// route, 500) has this body, and so has every declared `<status>: json::Error`.
// (src/HttpResponse.cpp, so a file that answers HTTP compiles no JSON library.)
std::string httpErrorJson(const std::string& error, const std::optional<std::string>& code = std::nullopt) noexcept;

// What an HTTP handler answers: a status its spec declares and the body, already written.
//
// Only an endpoint's generated `Result` makes one, through one static constructor per declared
// status (`Result::ok(note)`, `Result::notFound("no note 7")`), so a handler can't answer a status
// or a body its spec doesn't declare: it doesn't compile. boxpp adds only what it answers itself
// (400, 401, 500).
class HttpResponse
{
public:
  Pistache::Http::Code code() const noexcept
  {
    return code_;
  }

  const std::string& body() const noexcept
  {
    return body_;
  }

  // The body's media type; empty for a status without a body (`204: none`).
  const std::string& mime() const noexcept
  {
    return mime_;
  }

protected:
  HttpResponse(Pistache::Http::Code code, std::string body, std::string mime) noexcept : code_(code), body_(std::move(body)), mime_(std::move(mime))
  {
  }

private:
  Pistache::Http::Code code_;
  std::string body_;
  std::string mime_;
};

// Sends a response: `mime` empty sends the status alone. Pistache throws when it can't (a closed
// connection, a response already sent): that is logged here, never thrown on.
void sendHttp(Pistache::Http::ResponseWriter& res, Pistache::Http::Code code, const std::string& body, const std::string& mime) noexcept;

// Sends one of boxpp's own errors as a JSON Error.
void sendHttpError(Pistache::Http::ResponseWriter& res, Pistache::Http::Code code, const std::string& message) noexcept;

} // namespace boxpp
