#include <cstdint>

#include <boxpp/types/base64.hpp>

namespace boxpp
{

namespace
{

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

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

std::string encodeBytes(const uint8_t* data, const std::uint64_t size)
{
  std::string out;
  out.reserve((size + 2) / 3 * 4);
  std::uint64_t i = 0;
  for (; i + 2 < size; i += 3)
  {
    const uint32_t n = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8) | data[i + 2];
    out += kAlphabet[(n >> 18) & 63];
    out += kAlphabet[(n >> 12) & 63];
    out += kAlphabet[(n >> 6) & 63];
    out += kAlphabet[n & 63];
  }
  if (i + 1 == size)
  {
    const uint32_t n = uint32_t(data[i]) << 16;
    out += kAlphabet[(n >> 18) & 63];
    out += kAlphabet[(n >> 12) & 63];
    out += "==";
  }
  else if (i + 2 == size)
  {
    const uint32_t n = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8);
    out += kAlphabet[(n >> 18) & 63];
    out += kAlphabet[(n >> 12) & 63];
    out += kAlphabet[(n >> 6) & 63];
    out += '=';
  }
  return out;
}

} // namespace

Base64 encodeBase64(const std::vector<uint8_t>& bytes)
{
  return detail::StrongTypeAccess::make<Base64>(encodeBytes(bytes.data(), bytes.size()));
}

Base64 encodeBase64(const std::string_view bytes)
{
  return detail::StrongTypeAccess::make<Base64>(encodeBytes(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()));
}

std::vector<uint8_t> decodeBase64(const Base64& text)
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
