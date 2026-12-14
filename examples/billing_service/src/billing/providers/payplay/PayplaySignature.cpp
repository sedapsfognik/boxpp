#include "billing/providers/payplay/PayplaySignature.hpp"

#include "billing/crypto/Hashing.hpp"

namespace billing::providers::payplay
{

std::string signedText(const nlohmann::ordered_json& payload) noexcept
{
  // TODO(billing): today's dump() throws on invalid UTF-8 (a 500); here it is replaced, and the signature
  // then fails to match (a 400).
  const std::string text = payload.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
  std::string escaped;
  escaped.reserve(text.size());
  for (const char character : text)
  {
    if (character == '/')
    {
      escaped.append("\\/");
    }
    else
    {
      escaped.push_back(character);
    }
  }
  return escaped;
}

std::optional<std::string> callbackSignature(const nlohmann::ordered_json& payload, std::string_view key) noexcept
{
  if (payload.empty())
  {
    return std::nullopt;
  }
  return crypto::hmacSha256Hex(key, signedText(payload));
}

} // namespace billing::providers::payplay
