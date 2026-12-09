#pragma once

#include <optional>
#include <string>

#include <boxpp/service/HttpResponse.hpp>
#include <pistache/http.h>
#include <spdlog/spdlog.h>

// API Key authorization check macro.
// Validates X-API-Key header against the configured API key in settings.
// 'self' must be in scope (it always is inside BOXPP route lambdas) so that
// the log_401 HttpSettings flag can be checked.
#define BOXPP_AUTHORIZE_API_KEY(req, res, authSettings)                                                                                                        \
  do                                                                                                                                                           \
  {                                                                                                                                                            \
    auto apiKeyHeader = req.headers().tryGetRaw("X-API-Key");                                                                                                  \
    if (!apiKeyHeader)                                                                                                                                         \
      apiKeyHeader = req.headers().tryGetRaw("X-Auth-Token");                                                                                                  \
    if (!apiKeyHeader)                                                                                                                                         \
    {                                                                                                                                                          \
      if (boxpp_http_log_401_enabled(self))                                                                                                                    \
        spdlog::warn("[http] 401 missing auth key: {} {}", boxpp_http_method_name(req.method()), req.resource());                                              \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "X-API-Key or X-Auth-Token header required");                                              \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    if (apiKeyHeader->value() != authSettings->api_key())                                                                                                      \
    {                                                                                                                                                          \
      if (boxpp_http_log_401_enabled(self))                                                                                                                    \
        spdlog::warn("[http] 401 invalid API key: {} {}", boxpp_http_method_name(req.method()), req.resource());                                               \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid API key");                                                                        \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
  } while (0)
