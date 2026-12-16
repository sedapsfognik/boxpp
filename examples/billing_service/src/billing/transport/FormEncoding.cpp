#include "billing/transport/FormEncoding.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing
{

namespace
{

std::int32_t hexValue(char character) noexcept
{
  if (character >= '0' && character <= '9')
  {
    return character - '0';
  }

  if (character >= 'a' && character <= 'f')
  {
    return character - 'a' + 10;
  }

  if (character >= 'A' && character <= 'F')
  {
    return character - 'A' + 10;
  }

  return -1;
}

bool isUnreserved(char character) noexcept
{
  return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') || character == '-' ||
         character == '_' || character == '.' || character == '~';
}

} // namespace

std::string percentDecode(std::string_view text, bool plusIsSpace) noexcept
{
  std::string decoded;
  decoded.reserve(text.size());
  std::uint64_t index = 0;
  while (index < text.size())
  {
    const char character = boxpp::charAt(text, index);
    if (character == '%')
    {
      const std::int32_t high = hexValue(boxpp::charAt(text, index + 1));
      const std::int32_t low  = hexValue(boxpp::charAt(text, index + 2));
      if (high >= 0 && low >= 0)
      {
        decoded.push_back(static_cast<char>(high * 16 + low));
        index += 3;
        continue;
      }
    }

    decoded.push_back(plusIsSpace && character == '+' ? ' ' : character);
    ++index;
  }

  return decoded;
}

std::string percentEncode(std::string_view text) noexcept
{
  static constexpr std::string_view digits = "0123456789ABCDEF";
  std::string encoded;
  encoded.reserve(text.size() * 3);
  for (const char character : text)
  {
    if (isUnreserved(character))
    {
      encoded.push_back(character);
      continue;
    }

    const std::uint8_t byte = static_cast<std::uint8_t>(character);
    encoded.push_back('%');
    encoded.push_back(digits.at(byte >> 4U));
    encoded.push_back(digits.at(byte & 0x0FU));
  }

  return encoded;
}

std::map<std::string, std::string> decodeForm(std::string_view body, bool plusIsSpace) noexcept
{
  std::map<std::string, std::string> fields;
  std::uint64_t start = 0;
  while (start <= body.size())
  {
    const std::uint64_t ampersand = body.find('&', start);
    const std::uint64_t end       = ampersand == std::string_view::npos ? body.size() : ampersand;
    const std::string_view pair   = boxpp::slice(body, start, end - start);
    const std::uint64_t equals    = pair.find('=');
    if (equals != std::string_view::npos)
    {
      fields.insert_or_assign(percentDecode(boxpp::slice(pair, 0, equals), plusIsSpace), percentDecode(boxpp::slice(pair, equals + 1), plusIsSpace));
    }

    if (ampersand == std::string_view::npos)
    {
      break;
    }

    start = ampersand + 1;
  }

  return fields;
}

std::string encodeForm(const std::map<std::string, std::string>& fields) noexcept
{
  std::string body;
  for (const auto& [key, value] : fields)
  {
    if (!body.empty())
    {
      body.push_back('&');
    }

    body += percentEncode(key) + "=" + percentEncode(value);
  }

  return body;
}

} // namespace billing
