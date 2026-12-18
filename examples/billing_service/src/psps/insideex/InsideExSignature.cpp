#include "psps/insideex/InsideExSignature.hpp"

#include "logic/crypto/Hashing.hpp"

namespace billing::psps::insideex
{

namespace
{

// std::isspace in the "C" locale, which today's code calls: space, \t, \n, \v, \f, \r.
bool isWhitespace(char character) noexcept
{
  return character == ' ' || character == '\t' || character == '\n' || character == '\v' || character == '\f' || character == '\r';
}

} // namespace

std::string getSignedText(const nlohmann::json& data, std::string_view apiKey) noexcept
{
  const nlohmann::json signedArray = nlohmann::json::array({data, std::string(apiKey)});
  // TODO(billing): today's dump() throws on invalid UTF-8 (a 500); here it is replaced, and the signature
  // then fails to match (a 400).
  const std::string text = signedArray.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
  std::string compact;
  compact.reserve(text.size());
  for (const char character : text)
  {
    if (!isWhitespace(character))
    {
      compact.push_back(character);
    }
  }

  return compact;
}

std::optional<std::string> getCallbackSignature(const nlohmann::json& data, std::string_view apiKey) noexcept
{
  // sha256Hex is lower-case hex: today's boost hex (upper case) lowered.
  return crypto::sha256Hex(getSignedText(data, apiKey));
}

} // namespace billing::psps::insideex
