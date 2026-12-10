#pragma once

#include <cstdint>
#include <ctime>
#include <optional>
#include <string>

#include <boxpp/service/HttpResponse.hpp>
#include <pistache/http.h>

// The JWT checks the BOXPP_AUTHORIZE_JWT macro runs (src/JwtAuthorization.cpp).

// Decodes base64url (JWT uses base64url encoding).
std::string base64url_decode(const std::string& input);

// Verifies the HMAC-SHA512 signature of header.payload.
bool verify_jwt_signature(const std::string& header_payload, const std::string& signature_b64, const std::string& secret);

// The `exp` claim of the payload, if any.
std::optional<std::int64_t> extract_jwt_exp(const std::string& payload_json);

// JWT Authorization validation macro
// Validates the Authorization header contains a valid JWT token
// Uses AuthSettings passed from the service instance
// Returns 401 Unauthorized if validation fails
#define BOXPP_AUTHORIZE_JWT(req, res, authSettings)                                                                                                            \
  {                                                                                                                                                            \
    const auto authHeader = req.headers().tryGet<Pistache::Http::Header::Authorization>();                                                                     \
    if (!authHeader)                                                                                                                                           \
    {                                                                                                                                                          \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Authorization header required");                                                          \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    const std::string authValue = authHeader->value();                                                                                                         \
    if (authValue.substr(0, 7) != "Bearer ")                                                                                                                   \
    {                                                                                                                                                          \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid authorization header format. Expected: Bearer <token>");                          \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    const std::string token = authValue.substr(7);                                                                                                             \
    if (token.empty())                                                                                                                                         \
    {                                                                                                                                                          \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Empty JWT token");                                                                        \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    /* Parse JWT structure: header.payload.signature */                                                                                                        \
    const std::uint64_t first_dot  = token.find('.');                                                                                                          \
    const std::uint64_t second_dot = token.find('.', first_dot + 1);                                                                                           \
    if (first_dot == std::string::npos || second_dot == std::string::npos)                                                                                     \
    {                                                                                                                                                          \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid JWT format");                                                                     \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    const std::string header_payload = token.substr(0, second_dot);                                                                                            \
    const std::string signature_b64  = token.substr(second_dot + 1);                                                                                           \
    const std::string payload_b64    = token.substr(first_dot + 1, second_dot - first_dot - 1);                                                                \
    /* Verify signature using HMAC-SHA512 */                                                                                                                   \
    if (!verify_jwt_signature(header_payload, signature_b64, authSettings->jwt_hs512key()))                                                                    \
    {                                                                                                                                                          \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid JWT signature");                                                                  \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    /* Decode payload and check expiration */                                                                                                                  \
    const std::string payload_json = base64url_decode(payload_b64);                                                                                            \
    const auto exp                 = extract_jwt_exp(payload_json);                                                                                            \
    if (exp)                                                                                                                                                   \
    {                                                                                                                                                          \
      const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));                                                                                  \
      if (now >= *exp)                                                                                                                                         \
      {                                                                                                                                                        \
        boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "JWT token expired");                                                                    \
        return;                                                                                                                                                \
      }                                                                                                                                                        \
    }                                                                                                                                                          \
  }
