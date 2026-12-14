#pragma once

#include <string>

#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

namespace boxpp
{

/// The JWT check of an endpoint with `auth: jwt` (BOXPP_AUTH_jwt, HttpAuthMacros.hpp): the
/// Authorization header must be "Bearer <token>", the token's HMAC-SHA512 signature made with
/// `key`, and its `exp` (when it has one) in the future. Nothing else is checked (no iss, aud or
/// alg). True when the token passes; otherwise the 401 is sent and false returned.
bool authorizeJwt(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::string& key) noexcept;

} // namespace boxpp
