#pragma once

#include <cstdint>
#include <ctime>
#include <optional>
#include <string>

#include <boxpp/service/HttpResponse.hpp>
#include <pistache/http.h>

// The JWT checks the BOXPP_AUTHORIZE_JWT macro runs (src/JwtAuthorization.cpp).

namespace boxpp
{

// Decodes base64url (JWT uses base64url encoding).
std::string base64UrlDecode(const std::string& input);

// Verifies the HMAC-SHA512 signature of header.payload.
bool verifyJwtSignature(const std::string& headerPayload, const std::string& signatureB64, const std::string& secret);

// The `exp` claim of the payload, if any.
std::optional<std::int64_t> extractJwtExp(const std::string& payloadJson);

} // namespace boxpp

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
    const std::uint64_t firstDot  = token.find('.');                                                                                                           \
    const std::uint64_t secondDot = token.find('.', firstDot + 1);                                                                                             \
    if (firstDot == std::string::npos || secondDot == std::string::npos)                                                                                       \
    {                                                                                                                                                          \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid JWT format");                                                                     \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    const std::string headerPayload = token.substr(0, secondDot);                                                                                              \
    const std::string signatureB64  = token.substr(secondDot + 1);                                                                                             \
    const std::string payloadB64    = token.substr(firstDot + 1, secondDot - firstDot - 1);                                                                    \
    /* Verify signature using HMAC-SHA512 */                                                                                                                   \
    if (!boxpp::verifyJwtSignature(headerPayload, signatureB64, authSettings->jwt_hs512key()))                                                                 \
    {                                                                                                                                                          \
      boxpp::sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid JWT signature");                                                                  \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
    /* Decode payload and check expiration */                                                                                                                  \
    const std::string payloadJson = boxpp::base64UrlDecode(payloadB64);                                                                                        \
    const auto exp                = boxpp::extractJwtExp(payloadJson);                                                                                         \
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
