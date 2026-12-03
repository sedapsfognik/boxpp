#include "generated/cpp/service/DemoService/endpoints/TgCommandStart.hpp"

// Telegram /start command handler (declared in the spec as
// tgbot/command/start, on the `main` bot). Inside the macro body `this` is
// DemoService*, bot() is the bot that received the command (mainTgBot()) and
// `msg` is the inbound boxpp::TgMessage
// (msg.chatId, msg.fromUser, msg.text, ...). Start / end / execution time are
// logged automatically, so the body holds only business logic.

// clang-format off
BOXPP_TG_COMMAND(DemoService)
// clang-format on
{
  bot().sendMessage(msg.chatId, "Hello, @" + msg.fromUser + "! '" + getServiceName() + "' bot is online.");
}
