#pragma once

#include <cstdint>
#include <string>

namespace boxpp
{

/// One received Telegram message, the fields a handler needs (BOXPP_TG_MESSAGE's `msg`).
struct TgMessage
{
  std::int64_t updateId = 0; ///< Telegram update_id
  std::int64_t chatId   = 0; ///< Chat the message was sent in
  std::int64_t fromId   = 0; ///< Sender user id
  std::string fromUser;      ///< Sender @username (falls back to first_name)
  std::string text;          ///< Raw message text
  std::string command;       ///< Command without '/' and "@bot", lower case (e.g. "start"); empty if not a command
  std::string args;          ///< The text after the command (trimmed); the whole text when not a command
};

} // namespace boxpp
