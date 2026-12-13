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

std::int32_t decodeChar(const char c) noexcept
{
  if (c >= 'A' && c <= 'Z')
  {
    return c - 'A';
  }
  if (c >= 'a' && c <= 'z')
  {
    return c - 'a' + 26;
  }
  if (c >= '0' && c <= '9')
  {
    return c - '0' + 52;
  }
  if (c == '+')
  {
    return 62;
  }
  if (c == '/')
  {
    return 63;
  }
  return -1;
}

// The base64 text of `bytes` (a std::vector<uint8_t> or a std::string_view).
template<typename Bytes>
std::string encodeBytes(const Bytes& bytes) noexcept
{
  const std::uint64_t size = bytes.size();
  // Byte `i` (0 past the end), and the alphabet's character for six bits of `n`.
  const auto byteAt = [&bytes](const std::uint64_t i) noexcept -> uint32_t
  {
    const auto* const b = elementAt(bytes, i);
    return b == nullptr ? 0 : static_cast<uint8_t>(*b);
  };
  const auto sextet = [](const uint32_t n, const uint32_t shift) noexcept
  {
    return charAt(kAlphabet, (n >> shift) & 63);
  };
  std::string out;
  out.reserve((size + 2) / 3 * 4);
  for (std::uint64_t i = 0; i < size; i += 3)
  {
    const std::uint64_t left = size - i; // 1, 2, or 3 and more
    const uint32_t n         = (byteAt(i) << 16) | (byteAt(i + 1) << 8) | byteAt(i + 2);
    out += sextet(n, 18);
    out += sextet(n, 12);
    out += left > 1 ? sextet(n, 6) : '=';
    out += left > 2 ? sextet(n, 0) : '=';
  }
  return out;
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
  std::vector<uint8_t> out;
  out.reserve(value.size() / 4 * 3);
  uint32_t buffer   = 0;
  std::int32_t bits = 0;
  for (const char c : value)
  {
    const std::int32_t v = decodeChar(c);
    if (v < 0)
    {
      break; // '=' padding: the end
    }
    buffer = (buffer << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8)
    {
      bits -= 8;
      out.push_back(static_cast<uint8_t>((buffer >> bits) & 0xFF));
    }
  }
  return out;
}

} // namespace boxpp
