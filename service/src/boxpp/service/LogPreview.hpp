#pragma once

// boxpp::bodyPreview — a message body as it goes into a log line.
//
// Text stays readable in any language: printable ASCII, tabs, newlines and
// well-formed UTF-8 (Cyrillic, CJK, emoji, …) are kept as they are. Everything
// that could garble the log is escaped as \xHH: control bytes, C1 controls
// (U+0080–U+009F), invalid or overlong UTF-8, and a multi-byte character cut
// off by the length cap. The preview is capped at maxLen bytes of the body.

#include <cstdint>
#include <string>

#include <boxpp/CheckedAccess.hpp>

#include <string_view>

namespace boxpp::detail
{

/// Length of the well-formed UTF-8 sequence starting at s[i] (2–4), or 0 when
/// it is not one or does not end before `end`.
inline std::uint64_t utf8SequenceLength(const std::string& s, const std::uint64_t i, const std::uint64_t end) noexcept
{
  // Byte k, 0 past the end (0 is never a continuation byte, so the sequence fails).
  const auto byte = [&s](const std::uint64_t k) noexcept
  {
    return static_cast<std::uint8_t>(charAt(s, k));
  };
  const std::uint8_t c    = byte(i);
  const std::uint64_t len = (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
  if (len == 0)
  {
    return 0;
  }
  // allowed range of the second byte
  const std::uint8_t lo = c == 0xE0   ? 0xA0 // no overlong forms
                          : c == 0xF0 ? 0x90 // no overlong forms
                                      : 0x80;
  const std::uint8_t hi = c == 0xED   ? 0x9F // no UTF-16 surrogates
                          : c == 0xF4 ? 0x8F // nothing above U+10FFFF
                                      : 0xBF;
  if (i + len > end)
  {
    return 0;
  }
  if (byte(i + 1) < lo || byte(i + 1) > hi)
  {
    return 0;
  }
  for (std::uint64_t k = 2; k < len; ++k)
  {
    if (byte(i + k) < 0x80 || byte(i + k) > 0xBF)
    {
      return 0;
    }
  }
  // C1 controls U+0080–U+009F are encoded as C2 80 … C2 9F
  if (c == 0xC2 && byte(i + 1) <= 0x9F)
  {
    return 0;
  }
  return len;
}

} // namespace boxpp::detail

namespace boxpp
{
inline std::string bodyPreview(const std::string& body, const std::uint64_t maxLen = 8192) noexcept
{
  constexpr std::string_view kHex = "0123456789abcdef";
  std::string out;
  const std::uint64_t n = body.size() < maxLen ? body.size() : maxLen;
  out.reserve(n + 32);
  for (std::uint64_t i = 0; i < n;)
  {
    const std::uint8_t c = static_cast<std::uint8_t>(charAt(body, i));
    if (c == '\n' || c == '\t' || (c >= 0x20 && c < 0x7f))
    {
      out.push_back(static_cast<char>(c));
      ++i;
      continue;
    }
    if (const auto len = boxpp::detail::utf8SequenceLength(body, i, n))
    {
      out.append(body, i, len);
      i += len;
      continue;
    }
    out.push_back('\\');
    out.push_back('x');
    out.push_back(charAt(kHex, c >> 4));
    out.push_back(charAt(kHex, c & 0x0f));
    ++i;
  }
  if (body.size() > maxLen)
  {
    out += "...(";
    out += std::to_string(body.size());
    out += " bytes total)";
  }
  return out;
}
} // namespace boxpp
