#include <array>
#include <cstring>
#include <sstream>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/service/http/JwtAuthorization.hpp>
#include <openssl/bio.h>
#include <openssl/buffer.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>

namespace boxpp
{

// Helper function to decode base64url (JWT uses base64url encoding)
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

// Helper function to verify HMAC-SHA512 signature
bool verifyJwtSignature(const std::string& headerPayload, const std::string& signatureB64, const std::string& secret) noexcept
{
  const std::string signature = base64UrlDecode(signatureB64);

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

// Helper function to extract expiration from JWT payload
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

} // namespace boxpp
