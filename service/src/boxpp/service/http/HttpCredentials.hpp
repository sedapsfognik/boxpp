#pragma once

#include <boxpp/service/http/HttpCredential.hpp>
#include <boxpp/service/http/HttpRequest.hpp>

#include <string_view>

namespace boxpp
{

// Where an endpoint's credential is, one function per place of `auth: <credential>(<place>)`
// (spec-dialect.md, "HTTP"). A generated endpoint header passes the right one to its check
// (HttpAuthMacros.hpp).

/// `header <name>`: the header's value; `lowerCaseName` as HttpRequest::header() takes it.
HttpCredential headerCredential(const HttpRequest& req, std::string_view lowerCaseName) noexcept;

/// `query <name>`: the query parameter's value, percent-decoded.
HttpCredential queryCredential(const HttpRequest& req, std::string_view name) noexcept;

/// `bearer`: what follows "Bearer " in the authorization header (RFC 6750); nothing when the header is
/// absent, has another scheme or an empty value.
HttpCredential bearerCredential(const HttpRequest& req) noexcept;

} // namespace boxpp
