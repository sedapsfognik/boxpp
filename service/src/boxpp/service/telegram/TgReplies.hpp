#pragma once

// What a Telegram bot answers when it cannot run a handler. Free of I/O, so it is tested on its own
// (core/tests/service/TgTextTest.cpp).

#include <string>

#include <boxpp/service/telegram/TgBotClient.hpp>

#include <string_view>

namespace boxpp
{

/// The menu as text, one "\n/command — description" line per command.
std::string tgMenuText(const TgMenu& menu) noexcept;

/// The reply to a command the bot has no handler for: the menu.
std::string tgUnknownCommandReply(std::string_view command, const TgMenu& menu) noexcept;

/// The reply to plain text when the bot has no text handler: the menu.
std::string tgNotACommandReply(const TgMenu& menu) noexcept;

/// The reply when a handler throws (the exception is logged, never sent to the chat).
std::string tgInternalErrorReply() noexcept;

/// The reply to arguments that do not parse or validate as the message's model.
std::string tgInvalidArgsReply(std::string_view error, std::string_view usage) noexcept;

} // namespace boxpp
