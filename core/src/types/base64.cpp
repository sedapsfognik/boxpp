#include <boxpp/types/base64.hpp>

namespace boxpp
{

namespace
{

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int decodeChar(char c) noexcept
{
  if (c >= 'A' && c <= 'Z')
    return c - 'A';
  if (c >= 'a' && c <= 'z')
    return c - 'a' + 26;
  if (c >= '0' && c <= '9')
    return c - '0' + 52;
  if (c == '+')
    return 62;
  if (c == '/')
    return 63;
  return -1;
}

// Standard base64 with '=' padding — the same rule as spec/types/base64.yaml's pattern.
bool isBase64Text(const std::string& s) noexcept
{
  if (s.size() % 4 != 0)
  {
    return false;
  }
  std::size_t padding = 0;
  if (!s.empty() && s[s.size() - 1] == '=')
    padding = (s.size() >= 2 && s[s.size() - 2] == '=') ? 2 : 1;
  for (std::size_t i = 0; i < s.size() - padding; ++i)
  {
    if (decodeChar(s[i]) < 0)
    {
      return false;
    }
  }
  return true;
}

std::string encodeBytes(const uint8_t* data, std::size_t size)
{
  std::string out;
  out.reserve((size + 2) / 3 * 4);
  std::size_t i = 0;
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

ValueResult<Base64> Base64::create(std::string value) noexcept
{
  if (!isBase64Text(value))
  {
    return { std::nullopt, std::string("must be base64 text (A-Z a-z 0-9 + /, length a multiple of 4, '=' padding)") };
  }
  return { Base64(std::move(value)), std::nullopt };
}

Base64 Base64::encode(const std::vector<uint8_t>& bytes)
{
  return Base64(encodeBytes(bytes.data(), bytes.size()));
}

Base64 Base64::encode(std::string_view bytes)
{
  return Base64(encodeBytes(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()));
}

std::vector<uint8_t> Base64::decode() const
{
  std::vector<uint8_t> out;
  out.reserve(value_.size() / 4 * 3);
  uint32_t buffer = 0;
  int bits        = 0;
  for (const char c : value_)
  {
    const int v = decodeChar(c);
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
