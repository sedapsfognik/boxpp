#pragma once

// How a Telegram bot reads a chat message. Free of I/O, so it is tested on its own
// (core/tests/service/TgTextTest.cpp); TgBotClient uses it for every update.
//
// A message is a command when it starts with '/':
//
//   "/echo hello there"      → command "echo", args "hello there"
//   "/Echo@DemoBot  hi"      → command "echo", addressee "DemoBot", args "hi"
//   "hello"                  → plain text (no command)
//
// The command selects the handler (a message model of the bot's family, whose
// `const:` is the command); the args are parsed into the model.

#include <string>

#include <boxpp/service/telegram/TgText.hpp>

#include <string_view>

namespace boxpp
{

TgText parseTgText(std::string_view text) noexcept;

/// Whether "/cmd@other" names another bot than this one (in a group chat every
/// bot sees it; only the named one answers). Telegram usernames are case-insensitive.
bool tgForAnotherBot(const TgText& text, std::string_view ownUsername) noexcept;

/// A command as a bot keys its handlers: lower case, without the leading '/' ("/Start" and
/// "start" are both "start").
std::string tgCommandKey(std::string_view command) noexcept;

} // namespace boxpp
