#include <cstdint>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/types/Base64Encoding.hpp>
#include <boxpp/types/StrongTypeAccess.hpp>

#include <string_view>

namespace boxpp
{

namespace
{

constexpr std::string_view kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// The six bits a base64 character stands for, or -1 for '=' (and anything else).
std::int32_t decodeChar(const char character) noexcept
{
  if (character >= 'A' && character <= 'Z')
  {
    return character - 'A';
  }

  if (character >= 'a' && character <= 'z')
  {
    return character - 'a' + 26;
  }

  if (character >= '0' && character <= '9')
  {
    return character - '0' + 52;
  }

  if (character == '+')
  {
    return 62;
  }

  if (character == '/')
  {
    return 63;
  }

  return -1;
}

// Byte `index` of `bytes` as a number, 0 past the end (the padding of the last group).
template<typename Bytes>
uint32_t byteAt(const Bytes& bytes, const std::uint64_t index) noexcept
{
  const auto* const byte = elementAt(bytes, index);
  return byte == nullptr ? 0 : static_cast<uint8_t>(*byte);
}

// The alphabet's character for the six bits of `group` from bit `shift`.
char sextet(const uint32_t group, const uint32_t shift) noexcept
{
  return charAt(kAlphabet, (group >> shift) & 63);
}

// The base64 text of `bytes` (a std::vector<uint8_t> or a std::string_view).
template<typename Bytes>
std::string encodeBytes(const Bytes& bytes) noexcept
{
  const std::uint64_t size = bytes.size();
  std::string text;
  text.reserve((size + 2) / 3 * 4);
  for (std::uint64_t i = 0; i < size; i += 3)
  {
    const std::uint64_t left = size - i; // 1, 2, or 3 and more
    const uint32_t group     = (byteAt(bytes, i) << 16) | (byteAt(bytes, i + 1) << 8) | byteAt(bytes, i + 2);
    text += sextet(group, 18);
    text += sextet(group, 12);
    text += left > 1 ? sextet(group, 6) : '=';
    text += left > 2 ? sextet(group, 0) : '=';
  }

  return text;
}

} // namespace

Base64 encodeBase64(const std::vector<uint8_t>& bytes) noexcept
{
  return detail::StrongTypeAccess::make<Base64>(encodeBytes(bytes));
}

Base64 encodeBase64(const std::string_view bytes) noexcept
{
  return detail::StrongTypeAccess::make<Base64>(encodeBytes(bytes));
}

std::vector<uint8_t> decodeBase64(const Base64& text) noexcept
{
  const std::string& value = text.value();
  std::vector<uint8_t> bytes;
  bytes.reserve(value.size() / 4 * 3);
  uint32_t buffer   = 0;
  std::int32_t bits = 0;
  for (const char character : value)
  {
    const std::int32_t sixBits = decodeChar(character);
    if (sixBits < 0)
    {
      break; // '=' padding: the end
    }

    buffer = (buffer << 6) | static_cast<uint32_t>(sixBits);
    bits += 6;
    if (bits >= 8)
    {
      bits -= 8;
      bytes.push_back(static_cast<uint8_t>((buffer >> bits) & 0xFF));
    }
  }

  return bytes;
}

} // namespace boxpp
