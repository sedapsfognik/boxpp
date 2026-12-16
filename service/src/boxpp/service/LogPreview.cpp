#include <cstdint>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/LogPreview.hpp>

#include <string_view>

namespace boxpp
{

namespace
{

/// The byte at `index` as a number; 0 past the end (0 is never a continuation byte, so a
/// sequence that runs past the end fails).
std::uint8_t byteAt(const std::string& text, const std::uint64_t index) noexcept
{
  return static_cast<std::uint8_t>(charAt(text, index));
}

/// The length of the well-formed UTF-8 sequence starting at text[start] (2–4), or 0 when it is
/// not one or does not end before `end`.
std::uint64_t utf8SequenceLength(const std::string& text, const std::uint64_t start, const std::uint64_t end) noexcept
{
  const std::uint8_t lead    = byteAt(text, start);
  const std::uint64_t length = (lead >= 0xC2 && lead <= 0xDF) ? 2 : (lead >= 0xE0 && lead <= 0xEF) ? 3 : (lead >= 0xF0 && lead <= 0xF4) ? 4 : 0;
  if (length == 0)
  {
    return 0;
  }

  // The allowed range of the second byte.
  const std::uint8_t secondLowest  = lead == 0xE0   ? 0xA0 // no overlong forms
                                     : lead == 0xF0 ? 0x90 // no overlong forms
                                                    : 0x80;
  const std::uint8_t secondHighest = lead == 0xED   ? 0x9F // no UTF-16 surrogates
                                     : lead == 0xF4 ? 0x8F // nothing above U+10FFFF
                                                    : 0xBF;
  if (start + length > end)
  {
    return 0;
  }

  const std::uint8_t second = byteAt(text, start + 1);
  if (second < secondLowest || second > secondHighest)
  {
    return 0;
  }

  for (std::uint64_t k = 2; k < length; ++k)
  {
    const std::uint8_t continuation = byteAt(text, start + k);
    if (continuation < 0x80 || continuation > 0xBF)
    {
      return 0;
    }
  }

  // C1 controls U+0080–U+009F are encoded as C2 80 … C2 9F
  if (lead == 0xC2 && second <= 0x9F)
  {
    return 0;
  }

  return length;
}

} // namespace

std::string bodyPreview(const std::string& body, const std::uint64_t maxLength) noexcept
{
  constexpr std::string_view hexDigits = "0123456789abcdef";
  const std::uint64_t shown            = body.size() < maxLength ? body.size() : maxLength;
  std::string preview;
  preview.reserve(shown + 32);
  for (std::uint64_t i = 0; i < shown;)
  {
    const std::uint8_t byte = byteAt(body, i);
    if (byte == '\n' || byte == '\t' || (byte >= 0x20 && byte < 0x7f))
    {
      preview.push_back(static_cast<char>(byte));
      ++i;
      continue;
    }

    const std::uint64_t sequenceLength = utf8SequenceLength(body, i, shown);
    if (sequenceLength != 0)
    {
      preview.append(body, i, sequenceLength);
      i += sequenceLength;
      continue;
    }

    preview.push_back('\\');
    preview.push_back('x');
    preview.push_back(charAt(hexDigits, byte >> 4));
    preview.push_back(charAt(hexDigits, byte & 0x0f));
    ++i;
  }

  if (body.size() > maxLength)
  {
    preview += "...(" + std::to_string(body.size()) + " bytes total)";
  }

  return preview;
}

} // namespace boxpp
