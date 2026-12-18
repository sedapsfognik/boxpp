#include "logic/crypto/Hashing.hpp"

#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

#include <openssl/evp.h>
#include <openssl/hmac.h>

namespace billing::crypto
{

namespace
{

using Digest = std::vector<std::uint8_t>;

std::string hexOf(const Digest& bytes) noexcept
{
  static constexpr std::string_view digits = "0123456789abcdef";
  std::string text;
  text.reserve(bytes.size() * 2);
  for (const std::uint8_t byte : bytes)
  {
    text.push_back(digits.at(byte >> 4U));
    text.push_back(digits.at(byte & 0x0FU));
  }

  return text;
}

std::string getTextOf(const Digest& bytes) noexcept
{
  return std::string(bytes.begin(), bytes.end());
}

std::optional<Digest> digest(const EVP_MD* algorithm, std::string_view text) noexcept
{
  std::array<std::uint8_t, EVP_MAX_MD_SIZE> out{};
  unsigned int length = 0; // NOLINT: OpenSSL's out-parameter type
  // safe: OpenSSL's C API takes the bytes as void*
  if (EVP_Digest(text.data(), text.size(), out.data(), &length, algorithm, nullptr) != 1)
  {
    return std::nullopt;
  }

  return Digest(out.begin(), out.begin() + static_cast<std::int64_t>(length));
}

std::optional<Digest> hmac(const EVP_MD* algorithm, std::string_view key, std::string_view text) noexcept
{
  std::array<std::uint8_t, EVP_MAX_MD_SIZE> out{};
  unsigned int length = 0; // NOLINT: OpenSSL's out-parameter type

  // safe: OpenSSL's C API takes the key and the bytes as C pointers
  const std::uint8_t* const result = HMAC(algorithm,
                                          key.data(),
                                          static_cast<int>(key.size()),                       // NOLINT: OpenSSL's int
                                          reinterpret_cast<const std::uint8_t*>(text.data()), // safe: bytes of a string
                                          text.size(),
                                          out.data(),
                                          &length);

  if (result == nullptr)
  {
    return std::nullopt;
  }

  return Digest(out.begin(), out.begin() + static_cast<std::int64_t>(length));
}

std::optional<std::string> hexOrNothing(const std::optional<Digest>& bytes) noexcept
{
  return bytes ? std::optional<std::string>{hexOf(*bytes)} : std::nullopt;
}

std::optional<std::string> base64OrNothing(const std::optional<Digest>& bytes) noexcept
{
  return bytes ? std::optional<std::string>{base64Encode(getTextOf(*bytes))} : std::nullopt;
}

} // namespace

std::optional<std::string> md5Hex(std::string_view text) noexcept
{
  return hexOrNothing(digest(EVP_md5(), text));
}

std::optional<std::string> sha1Hex(std::string_view text) noexcept
{
  return hexOrNothing(digest(EVP_sha1(), text));
}

std::optional<std::string> sha256Hex(std::string_view text) noexcept
{
  return hexOrNothing(digest(EVP_sha256(), text));
}

std::optional<std::string> sha512Hex(std::string_view text) noexcept
{
  return hexOrNothing(digest(EVP_sha512(), text));
}

std::optional<std::string> hmacSha256Hex(std::string_view key, std::string_view text) noexcept
{
  return hexOrNothing(hmac(EVP_sha256(), key, text));
}

std::optional<std::string> hmacSha512Hex(std::string_view key, std::string_view text) noexcept
{
  return hexOrNothing(hmac(EVP_sha512(), key, text));
}

std::optional<std::string> hmacSha1Hex(std::string_view key, std::string_view text) noexcept
{
  return hexOrNothing(hmac(EVP_sha1(), key, text));
}

std::optional<std::string> sha256Base64(std::string_view text) noexcept
{
  return base64OrNothing(digest(EVP_sha256(), text));
}

std::optional<std::string> md5Base64(std::string_view text) noexcept
{
  return base64OrNothing(digest(EVP_md5(), text));
}

std::optional<std::string> hmacSha256Base64(std::string_view key, std::string_view text) noexcept
{
  return base64OrNothing(hmac(EVP_sha256(), key, text));
}

std::optional<std::string> hmacSha512Base64(std::string_view key, std::string_view text) noexcept
{
  return base64OrNothing(hmac(EVP_sha512(), key, text));
}

std::string base64Encode(std::string_view bytes) noexcept
{
  static constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string text;
  text.reserve(((bytes.size() + 2) / 3) * 4);
  std::uint64_t index = 0;
  while (index + 2 < bytes.size())
  {
    const std::uint32_t triple = (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes.at(index))) << 16U) |
                                 (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes.at(index + 1))) << 8U) |
                                 static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes.at(index + 2)));

    text.push_back(alphabet.at((triple >> 18U) & 0x3FU));
    text.push_back(alphabet.at((triple >> 12U) & 0x3FU));
    text.push_back(alphabet.at((triple >> 6U) & 0x3FU));
    text.push_back(alphabet.at(triple & 0x3FU));
    index += 3;
  }

  const std::uint64_t left = bytes.size() - index;
  if (left == 1)
  {
    const std::uint32_t single = static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes.at(index))) << 16U;
    text.push_back(alphabet.at((single >> 18U) & 0x3FU));
    text.push_back(alphabet.at((single >> 12U) & 0x3FU));
    text.append("==");
  }

  if (left == 2)
  {
    const std::uint32_t pair = (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes.at(index))) << 16U) |
                               (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes.at(index + 1))) << 8U);

    text.push_back(alphabet.at((pair >> 18U) & 0x3FU));
    text.push_back(alphabet.at((pair >> 12U) & 0x3FU));
    text.push_back(alphabet.at((pair >> 6U) & 0x3FU));
    text.push_back('=');
  }

  return text;
}

std::optional<std::string> base64Decode(std::string_view text) noexcept
{
  std::string bytes;
  std::uint32_t buffer = 0;
  std::int32_t bits    = 0;
  for (const char character : text)
  {
    if (character == '=')
    {
      break;
    }

    const std::int32_t value = (character >= 'A' && character <= 'Z')   ? character - 'A'
                               : (character >= 'a' && character <= 'z') ? character - 'a' + 26
                               : (character >= '0' && character <= '9') ? character - '0' + 52
                               : (character == '+' || character == '-') ? 62
                               : (character == '/' || character == '_') ? 63
                                                                        : -1;

    if (value < 0)
    {
      return std::nullopt;
    }

    buffer = (buffer << 6U) | static_cast<std::uint32_t>(value);
    bits += 6;
    if (bits >= 8)
    {
      bits -= 8;
      bytes.push_back(static_cast<char>((buffer >> static_cast<std::uint32_t>(bits)) & 0xFFU));
    }
  }

  return bytes;
}

std::string toUpper(std::string_view text) noexcept
{
  std::string upper(text);
  for (char& character : upper)
  {
    character = static_cast<char>(std::toupper(static_cast<std::uint8_t>(character)));
  }

  return upper;
}

std::string toLower(std::string_view text) noexcept
{
  std::string lower(text);
  for (char& character : lower)
  {
    character = static_cast<char>(std::tolower(static_cast<std::uint8_t>(character)));
  }

  return lower;
}

bool sameSignature(std::string_view received, std::string_view expected) noexcept
{
  if (received.size() != expected.size())
  {
    return false;
  }

  std::uint8_t difference = 0;
  for (std::uint64_t index = 0; index < received.size(); ++index)
  {
    difference |= static_cast<std::uint8_t>(received.at(index) ^ expected.at(index));
  }

  return difference == 0;
}

} // namespace billing::crypto
