#pragma once

#include <string>

#include <boxpp/service/http/HttpCredential.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

namespace boxpp
{

/// The check of an endpoint with `auth: jwt(<place>)` (BOXPP_AUTH_JWT, HttpAuthMacros.hpp): the token
/// found where the spec says (`jwt(bearer)`: "authorization: Bearer <token>") must carry the HMAC-SHA512
/// signature made with `key` (the server's `jwt_hs512key`), and its `exp` (when it has one) must be in
/// the future. Nothing else is checked (no iss, aud or alg). True when the token passes; otherwise the
/// 401 is sent and false returned.
bool authorizeJwt(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const HttpCredential& given, const std::string& key) noexcept;

} // namespace boxpp
