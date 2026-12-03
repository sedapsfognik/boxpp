#pragma once

// boxpp_body_preview — a message body as it goes into a log line.
//
// Text stays readable in any language: printable ASCII, tabs, newlines and
// well-formed UTF-8 (Cyrillic, CJK, emoji, …) are kept as they are. Everything
// that could garble the log is escaped as \xHH: control bytes, C1 controls
// (U+0080–U+009F), invalid or overlong UTF-8, and a multi-byte character cut
// off by the length cap. The preview is capped at maxLen bytes of the body.

#include <string>

namespace boxpp::detail
{

/// Length of the well-formed UTF-8 sequence starting at s[i] (2–4), or 0 when
/// it is not one or does not end before `end`.
inline std::string::size_type utf8SequenceLength(const std::string& s, std::string::size_type i, std::string::size_type end)
{
  const auto byte = [&](std::string::size_type k) { return static_cast<unsigned char>(s[k]); };
  const unsigned char c = byte(i);
  std::string::size_type len = 0;
  unsigned char lo = 0x80, hi = 0xBF; // allowed range of the second byte
  if (c >= 0xC2 && c <= 0xDF)
  {
    len = 2;
  }
  else if (c >= 0xE0 && c <= 0xEF)
  {
    len = 3;
    if (c == 0xE0)
      lo = 0xA0; // no overlong forms
    if (c == 0xED)
      hi = 0x9F; // no UTF-16 surrogates
  }
  else if (c >= 0xF0 && c <= 0xF4)
  {
    len = 4;
    if (c == 0xF0)
      lo = 0x90; // no overlong forms
    if (c == 0xF4)
      hi = 0x8F; // nothing above U+10FFFF
  }
  else
  {
    return 0;
  }
  if (i + len > end)
    return 0;
  if (byte(i + 1) < lo || byte(i + 1) > hi)
    return 0;
  for (std::string::size_type k = 2; k < len; ++k)
  {
    if (byte(i + k) < 0x80 || byte(i + k) > 0xBF)
      return 0;
  }
  // C1 controls U+0080–U+009F are encoded as C2 80 … C2 9F
  if (c == 0xC2 && byte(i + 1) <= 0x9F)
    return 0;
  return len;
}

} // namespace boxpp::detail

inline std::string boxpp_body_preview(const std::string& body, std::string::size_type maxLen = 8192)
{
  static const char hex[] = "0123456789abcdef";
  std::string out;
  const std::string::size_type n = body.size() < maxLen ? body.size() : maxLen;
  out.reserve(n + 32);
  for (std::string::size_type i = 0; i < n;)
  {
    const unsigned char c = static_cast<unsigned char>(body[i]);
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
    out.push_back(hex[c >> 4]);
    out.push_back(hex[c & 0x0f]);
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
