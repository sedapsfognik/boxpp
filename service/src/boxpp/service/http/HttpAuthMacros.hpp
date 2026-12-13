#pragma once

// The authorization step of BOXPP_HTTP (HttpRouteMacros.hpp). A generated endpoint header with
// `auth:` defines its check as one of these:
//
//   #define BOXPP_ENDPOINT_<op>_AUTH_CHECK(req, res, service) BOXPP_AUTH_jwt(req, res, service->getHttpSettings(…))
//
// Each expands, inside the route function, to the call of its check with the key of the endpoint's
// HTTP server; when the check fails (the 401 is already sent), the route returns.

#include <boxpp/service/http/ApiKeyAuthorization.hpp>
#include <boxpp/service/http/JwtAuthorization.hpp>

#define BOXPP_AUTH_jwt(req, res, authSettings)                                                                                                                 \
  if (!boxpp::authorizeJwt((req), (res), (authSettings)->jwt_hs512key()))                                                                                      \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }

#define BOXPP_AUTH_api_key(req, res, authSettings)                                                                                                             \
  if (!boxpp::authorizeApiKey((req), (res), (authSettings)->api_key()))                                                                                        \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }
