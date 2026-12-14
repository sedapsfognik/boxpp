#pragma once

#include <string>

#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

namespace boxpp
{

/// The API key check of an endpoint with `auth: api_key` (BOXPP_AUTH_api_key, HttpAuthMacros.hpp):
/// the X-API-Key header (or X-Auth-Token) must be the server's API key. True when it is; otherwise
/// the 401 is sent (and logged when the server's log_401 is set) and false returned.
bool authorizeApiKey(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::string& apiKey) noexcept;

} // namespace boxpp
