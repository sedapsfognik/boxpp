#include "billing/providers/payplace/PayplaceSignature.hpp"

#include "billing/crypto/Hashing.hpp"

#include <charconv>
#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::providers::payplace
{

namespace
{

/// The bytes lower-case hex text stands for; std::nullopt for text that isn't hex pairs.
std::optional<std::string> bytesOfHex(std::string_view hex) noexcept
{
  if (hex.size() % 2 != 0)
  {
    return std::nullopt;
  }
  std::string bytes;
  bytes.reserve(hex.size() / 2);
  for (std::uint64_t index = 0; index < hex.size(); index += 2)
  {
    const std::string_view pair       = boxpp::slice(hex, index, 2);
    std::uint8_t byte                 = 0;
    const std::from_chars_result read = std::from_chars(pair.data(), pair.data() + pair.size(), byte, 16);
    if (read.ec != std::errc{} || read.ptr != pair.data() + pair.size())
    {
      return std::nullopt;
    }
    bytes.push_back(static_cast<char>(byte));
  }
  return bytes;
}

} // namespace

std::optional<std::string> signatureOf(std::string_view privateKey, std::string_view rawBody) noexcept
{
  std::string message;
  message.reserve(privateKey.size() * 2 + rawBody.size());
  message.append(privateKey);
  message.append(rawBody);
  message.append(privateKey);
  // TODO(billing): billing/crypto has no raw SHA1 digest to base64 (it has sha256Base64, md5Base64); the hex
  // digest is turned back into bytes here (docs/requests/payplace.md asks for crypto::sha1Base64).
  const std::optional<std::string> hex = crypto::sha1Hex(message);
  if (!hex)
  {
    return std::nullopt;
  }
  const std::optional<std::string> digest = bytesOfHex(*hex);
  if (!digest)
  {
    return std::nullopt;
  }
  return crypto::base64Encode(*digest);
}

bool signatureMatches(std::string_view received, std::string_view privateKey, std::string_view rawBody) noexcept
{
  const std::optional<std::string> expected = signatureOf(privateKey, rawBody);
  return expected.has_value() && crypto::sameSignature(received, *expected);
}

} // namespace billing::providers::payplace
