#pragma once

#include <string>

#include <boxpp/service/http/HttpCredential.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

namespace boxpp
{

/// The check of an endpoint with `auth: key(<place>)` (BOXPP_AUTH_KEY, HttpAuthMacros.hpp): the
/// credential found where the spec says must be the server's API key (its `api_key` setting). True
/// when it is; otherwise the 401 is sent (and logged when the server's log_401 is set) and false
/// returned.
bool authorizeKey(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const HttpCredential& given, const std::string& key) noexcept;

} // namespace boxpp
