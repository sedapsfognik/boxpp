#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/telegram/TgTextParsing.hpp>

#include <string_view>

namespace boxpp
{

namespace
{

bool isSpace(const char character) noexcept
{
  return std::isspace(static_cast<unsigned char>(character)) != 0;
}

std::string trimmed(const std::string_view text) noexcept
{
  std::uint64_t begin = 0;
  std::uint64_t end   = text.size();
  while (begin < end && isSpace(charAt(text, begin)))
  {
    ++begin;
  }

  while (end > begin && isSpace(charAt(text, end - 1)))
  {
    --end;
  }

  return std::string(slice(text, begin, end - begin));
}

std::string lowerCase(std::string text) noexcept
{
  std::transform(text.begin(),
                 text.end(),
                 text.begin(),
                 [](const unsigned char character)
                 {
                   return static_cast<char>(std::tolower(character));
                 });

  return text;
}

} // namespace

TgText parseTgText(const std::string_view text) noexcept
{
  if (charAt(text, 0) != '/')
  {
    return TgText{{}, {}, trimmed(text)};
  }

  std::uint64_t end = 1;
  while (end < text.size() && !isSpace(charAt(text, end)))
  {
    ++end;
  }

  const std::string_view named = slice(text, 1, end - 1); // "echo" or "echo@DemoBot"
  const std::uint64_t at       = named.find('@');
  const bool hasAddressee      = at != std::string_view::npos;
  const std::string_view word  = hasAddressee ? slice(named, 0, at) : named;
  if (word.empty()) // "/" or "/@bot": not a command
  {
    return TgText{{}, {}, trimmed(text)};
  }

  return TgText{
    .command   = lowerCase(std::string(word)),
    .addressee = hasAddressee ? std::string(slice(named, at + 1)) : std::string(),
    .args      = trimmed(slice(text, end)),
  };
}

bool tgForAnotherBot(const TgText& text, const std::string_view ownUsername) noexcept
{
  return !text.addressee.empty() && !ownUsername.empty() && lowerCase(text.addressee) != lowerCase(std::string(ownUsername));
}

std::string tgCommandKey(const std::string_view command) noexcept
{
  return lowerCase(std::string(charAt(command, 0) == '/' ? slice(command, 1) : command));
}

} // namespace boxpp
