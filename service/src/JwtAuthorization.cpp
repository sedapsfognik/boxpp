#include <sstream>

#include <boxpp/service/JwtAuthorization.hpp>
#include <openssl/bio.h>
#include <openssl/buffer.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>

// Helper function to decode base64url (JWT uses base64url encoding)
std::string base64url_decode(const std::string& input)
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
  const std::int32_t decodedLength = BIO_read(bio, &decoded[0], static_cast<int>(base64.length()));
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
bool verify_jwt_signature(const std::string& header_payload, const std::string& signature_b64, const std::string& secret)
{
  const std::string signature = base64url_decode(signature_b64);

  unsigned char hmac_result[EVP_MAX_MD_SIZE];
  unsigned int hmac_len;

  HMAC(EVP_sha512(),
       secret.c_str(),
       static_cast<int>(secret.length()),
       reinterpret_cast<const unsigned char*>(header_payload.c_str()),
       header_payload.length(),
       hmac_result,
       &hmac_len);

  return (hmac_len == signature.length() && std::memcmp(hmac_result, signature.data(), hmac_len) == 0);
}

// Helper function to extract expiration from JWT payload
std::optional<std::int64_t> extract_jwt_exp(const std::string& payload_json)
{
  // Simple extraction of "exp": value from JSON
  const std::uint64_t exp_pos = payload_json.find("\"exp\"");
  if (exp_pos == std::string::npos)
  {
    return std::nullopt;
  }

  const std::uint64_t colon_pos = payload_json.find(":", exp_pos);
  if (colon_pos == std::string::npos)
  {
    return std::nullopt;
  }

  const std::uint64_t num_start = payload_json.find_first_of("0123456789", colon_pos);
  if (num_start == std::string::npos)
  {
    return std::nullopt;
  }

  const std::uint64_t digits_end = payload_json.find_first_not_of("0123456789", num_start);
  const std::uint64_t num_end    = digits_end == std::string::npos ? payload_json.length() : digits_end;

  try
  {
    return static_cast<std::int64_t>(std::stoll(payload_json.substr(num_start, num_end - num_start)));
  }
  catch (...)
  {
    return std::nullopt;
  }
}
