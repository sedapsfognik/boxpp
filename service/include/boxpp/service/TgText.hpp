#pragma once

// How a Telegram bot reads a chat message, and what it answers when it cannot
// run a handler. Header-only and free of I/O, so it is tested on its own
// (core/tests/service/test_tg_text.cpp); TgBotClient uses it for every update.
//
// A message is a command when it starts with '/':
//
//   "/echo hello there"      → command "echo", args "hello there"
//   "/Echo@DemoBot  hi"      → command "echo", addressee "DemoBot", args "hi"
//   "hello"                  → plain text (no command)
//
// The command selects the handler (a message model of the bot's family, whose
// `const:` is the command); the args are parsed into the model.

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace boxpp
{

/// A chat message split into its command, the bot it names and the rest.
struct TgText
{
  std::string command;   ///< lower case, without '/' and "@bot"; empty for plain text
  std::string addressee; ///< the "@bot" of "/cmd@bot", without '@'; empty when not given
  std::string args;      ///< the text after the command, trimmed; the whole text for plain text
};

namespace detail
{

inline bool tgSpace(char c)
{
  return std::isspace(static_cast<unsigned char>(c)) != 0;
}

inline std::string tgTrim(std::string_view s)
{
  std::size_t b = 0;
  std::size_t e = s.size();
  while (b < e && tgSpace(s[b]))
  {
    ++b;
  }
  while (e > b && tgSpace(s[e - 1]))
  {
    --e;
  }
  return std::string(s.substr(b, e - b));
}

inline std::string tgLower(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

} // namespace detail

inline TgText parseTgText(std::string_view text)
{
  TgText out;
  if (text.empty() || text.front() != '/')
  {
    out.args = detail::tgTrim(text);
    return out;
  }
  std::size_t end = 1;
  while (end < text.size() && !detail::tgSpace(text[end]))
  {
    ++end;
  }
  std::string_view word = text.substr(1, end - 1); // "echo" or "echo@DemoBot"
  const auto at         = word.find('@');
  if (at != std::string_view::npos)
  {
    out.addressee = std::string(word.substr(at + 1));
    word          = word.substr(0, at);
  }
  if (word.empty()) // "/" or "/@bot": not a command
  {
    return TgText{ {}, {}, detail::tgTrim(text) };
  }
  out.command = detail::tgLower(std::string(word));
  out.args    = detail::tgTrim(text.substr(end));
  return out;
}

/// Whether "/cmd@other" names another bot than this one (in a group chat every
/// bot sees it; only the named one answers). Telegram usernames are case-insensitive.
inline bool tgForAnotherBot(const TgText& text, std::string_view ownUsername)
{
  return !text.addressee.empty() && !ownUsername.empty() &&
         detail::tgLower(text.addressee) != detail::tgLower(std::string(ownUsername));
}

/// The bot's commands: (command without '/', description), as in its menu.
using TgMenu = std::vector<std::pair<std::string, std::string>>;

inline std::string tgMenuText(const TgMenu& menu)
{
  std::string out;
  for (const auto& [command, description] : menu)
  {
    out += "\n/" + command + " — " + description;
  }
  return out;
}

inline std::string tgUnknownCommandReply(std::string_view command, const TgMenu& menu)
{
  return "Unknown command /" + std::string(command) + "." + (menu.empty() ? "" : " Commands:" + tgMenuText(menu));
}

inline std::string tgNotACommandReply(const TgMenu& menu)
{
  return menu.empty() ? std::string("This bot takes no messages.") : "Send a command:" + tgMenuText(menu);
}

/// The reply when a handler throws (the exception is logged, never sent to the chat).
inline constexpr const char* kTgInternalErrorReply = "\xE2\x9A\xA0\xEF\xB8\x8F Something went wrong. Please try again later."; // ⚠️

/// The reply to arguments that do not parse or validate as the message's model.
inline std::string tgInvalidArgsReply(std::string_view error, std::string_view usage)
{
  std::string out = "\xE2\x9A\xA0\xEF\xB8\x8F " + std::string(error); // ⚠️
  if (!usage.empty())
  {
    out += "\nUsage: " + std::string(usage);
  }
  return out;
}

} // namespace boxpp
