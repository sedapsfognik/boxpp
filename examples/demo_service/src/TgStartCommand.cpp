#include "generated/cpp/service/DemoService/endpoints/TgCommandStart.hpp"

// Telegram /start command handler (declared in the spec as
// tgbot/command/start). Inside the macro body `this` is DemoService* — every
// subsystem accessor is available — and `msg` is the inbound boxpp::TgMessage
// (msg.chatId, msg.fromUser, msg.text, ...). Start / end / execution time are
// logged automatically, so the body holds only business logic.

// clang-format off
BOXPP_TG_COMMAND(DemoService)
// clang-format on
{
  getTgBot().sendMessage(msg.chatId, "Hello, @" + msg.fromUser + "! '" + getServiceName() + "' bot is online.");
}
