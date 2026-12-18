#pragma once

// The authorization step of BOXPP_HTTP (HttpRouteMacros.hpp). A generated endpoint header with an
// `auth:` defines its check as one of these, with the credential read where the spec says
// (HttpCredentials.hpp):
//
//   // auth: key(header x-api-key)
//   #define BOXPP_ENDPOINT_<op>_AUTH_CHECK(req, res, service) \
//     BOXPP_AUTH_KEY(req, res, service->getHttpSettings(…), boxpp::headerCredential(req, "x-api-key"))
//
// Each expands, inside the route function, to the call of its check with the key of the endpoint's
// HTTP server (`api_key` for a key, `jwt_hs512key` for a JWT); when the check fails (the 401 is
// already sent), the route returns.

#include <boxpp/service/http/HttpCredentials.hpp>
#include <boxpp/service/http/JwtAuthorization.hpp>
#include <boxpp/service/http/KeyAuthorization.hpp>

#define BOXPP_AUTH_KEY(req, res, httpSettings, credential)                                                                                                     \
  if (!boxpp::authorizeKey((req), (res), (credential), (httpSettings)->apiKey()))                                                                              \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }

#define BOXPP_AUTH_JWT(req, res, httpSettings, credential)                                                                                                     \
  if (!boxpp::authorizeJwt((req), (res), (credential), (httpSettings)->jwtHs512key()))                                                                         \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }
