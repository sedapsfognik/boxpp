#include "generated/cpp/service/DemoService/endpoints/TgMainStart.hpp"

// Bot `main`, /start — the Start command (models/telegram/Start.yaml, a
// MainCommand with `command: const start`). Inside the body `this` is
// DemoService*, bot() is the bot that received the command, `msg` is the
// boxpp::TgMessage (chatId, fromUser, text, command, args). Start / end /
// execution time are logged automatically.

// clang-format off
BOXPP_TG_MESSAGE(DemoService, Start, msg)
// clang-format on
{
  bot().sendMessage(msg.chatId, "Hello, @" + msg.fromUser + "! '" + getServiceName() + "' is online. Commands:" +
                                  boxpp::tgMenuText(bot().menu()));
}
