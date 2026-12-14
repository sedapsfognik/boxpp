#include <array>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <optional>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/service/http/HttpSending.hpp>
#include <boxpp/service/http/JwtAuthorization.hpp>
#include <openssl/bio.h>
#include <openssl/buffer.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>

#include <string_view>

namespace boxpp
{

namespace
{

/// Decodes base64url (the encoding of a JWT's parts).
std::string base64UrlDecode(const std::string& input) noexcept
{
  std::string base64 = input;
  // Convert base64url to base64
  for (char& c : base64)
  {
    if (c == '-')
    {
      c = '+';
    }
    else if (c == '_')
    {
      c = '/';
    }
  }
  // Add padding
  while (base64.length() % 4 != 0)
  {
    base64 += '=';
  }

  BIO* const b64 = BIO_new(BIO_f_base64());
  BIO_set_flags(b64, BIO_FLAGS_BASE64_NO_NL);
  BIO* const bio = BIO_push(b64, BIO_new_mem_buf(base64.data(), static_cast<int>(base64.length())));

  std::string decoded(base64.length(), '\0');
  const std::int32_t decodedLength = BIO_read(bio, decoded.data(), static_cast<int>(base64.length()));
  BIO_free_all(bio);

  if (decodedLength > 0)
  {
    decoded.resize(static_cast<std::uint64_t>(decodedLength));
  }
  else
  {
    decoded.clear();
  }
  return decoded;
}

/// Whether `signatureBase64` is the HMAC-SHA512 signature of header.payload made with `secret`.
bool verifyJwtSignature(const std::string& headerPayload, const std::string& signatureBase64, const std::string& secret) noexcept
{
  const std::string signature = base64UrlDecode(signatureBase64);

  std::array<unsigned char, EVP_MAX_MD_SIZE> hmacResult{};
  unsigned int hmacLen = 0;

  const unsigned char* const digest = HMAC(EVP_sha512(),
                                           secret.c_str(),
                                           static_cast<int>(secret.length()),
                                           reinterpret_cast<const unsigned char*>(headerPayload.c_str()), // safe: OpenSSL's C API takes bytes
                                           headerPayload.length(),
                                           hmacResult.data(),
                                           &hmacLen);

  return digest != nullptr && hmacLen <= hmacResult.size() && hmacLen == signature.length() && std::memcmp(hmacResult.data(), signature.data(), hmacLen) == 0;
}

/// The `exp` claim of the payload, if any.
std::optional<std::int64_t> extractJwtExp(const std::string& payloadJson) noexcept
{
  // Simple extraction of "exp": value from JSON
  const std::uint64_t expPos = payloadJson.find("\"exp\"");
  if (expPos == std::string::npos)
  {
    return std::nullopt;
  }

  const std::uint64_t colonPos = payloadJson.find(":", expPos);
  if (colonPos == std::string::npos)
  {
    return std::nullopt;
  }

  const std::uint64_t numStart = payloadJson.find_first_of("0123456789", colonPos);
  if (numStart == std::string::npos)
  {
    return std::nullopt;
  }

  const std::uint64_t digitsEnd = payloadJson.find_first_not_of("0123456789", numStart);
  const std::uint64_t numEnd    = digitsEnd == std::string::npos ? payloadJson.length() : digitsEnd;

  return detail::numberFromText<std::int64_t>(slice(payloadJson, numStart, numEnd - numStart));
}

} // namespace

bool authorizeJwt(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::string& key) noexcept
{
  const std::optional<std::string_view> authorization = req.header("authorization");
  if (!authorization)
  {
    sendHttpError(res, Pistache::Http::Code::Unauthorized, "Authorization header required");
    return false;
  }
  if (slice(*authorization, 0, 7) != "Bearer ")
  {
    sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid authorization header format. Expected: Bearer <token>");
    return false;
  }
  const std::string token(slice(*authorization, 7));
  if (token.empty())
  {
    sendHttpError(res, Pistache::Http::Code::Unauthorized, "Empty JWT token");
    return false;
  }
  // header.payload.signature
  const std::uint64_t firstDot  = token.find('.');
  const std::uint64_t secondDot = token.find('.', firstDot + 1);
  if (firstDot == std::string::npos || secondDot == std::string::npos)
  {
    sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid JWT format");
    return false;
  }
  const std::string headerPayload(slice(token, 0, secondDot));
  const std::string signatureBase64(slice(token, secondDot + 1));
  const std::string payloadBase64(slice(token, firstDot + 1, secondDot - firstDot - 1));
  if (!verifyJwtSignature(headerPayload, signatureBase64, key))
  {
    sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid JWT signature");
    return false;
  }
  const std::optional<std::int64_t> expiresAt = extractJwtExp(base64UrlDecode(payloadBase64));
  if (expiresAt && static_cast<std::int64_t>(std::time(nullptr)) >= *expiresAt)
  {
    sendHttpError(res, Pistache::Http::Code::Unauthorized, "JWT token expired");
    return false;
  }
  return true;
}

} // namespace boxpp
