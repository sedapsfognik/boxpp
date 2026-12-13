#pragma once

#include <optional>
#include <string>

#include <boxpp/service/http/HttpResponse.hpp>
#include <pistache/http.h>
#include <spdlog/spdlog.h>

// API Key authorization check macro.
// Validates X-API-Key header (or X-Auth-Token) against the configured API key in settings;
// `req` is the boxpp::HttpRequest of the route (its headers are read once per request).
// 'self' must be in scope (it always is inside BOXPP route lambdas) so that
// the log_401 HttpSettings flag can be checked.
#define BOXPP_AUTHORIZE_API_KEY(req, res, authSettings)                                                                                                        \
  do                                                                                                                                                           \
  {                                                                                                                                                            \
    const auto apiKeyHeader = [&req]()                                                                                                                         \
    {                                                                                                                                                          \
      const auto key = req.header("x-api-key");                                                                                                                \
      return key ? key : req.header("x-auth-token");                                                                                                           \
    }();                                                                                                                                                       \
    if (!apiKeyHeader)                                                                                                                                         \
    {                                                                                                                                                          \
      if (boxpp::httpLog401Enabled(self))                                                                                                                      \
        spdlog::warn("[http] 401 missing auth key: {} {}", req.methodName(), req.path());                                                                      \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "X-API-Key or X-Auth-Token header required");                                              \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    if (*apiKeyHeader != authSettings->api_key())                                                                                                              \
    {                                                                                                                                                          \
      if (boxpp::httpLog401Enabled(self))                                                                                                                      \
        spdlog::warn("[http] 401 invalid API key: {} {}", req.methodName(), req.path());                                                                       \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid API key");                                                                        \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
  } while (0)
