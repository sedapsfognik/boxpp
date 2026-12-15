#include "generated/cpp/service/DemoService/endpoints/TgMainStart.hpp"

#include <boxpp/service/telegram/TgReplies.hpp>

// Bot `main`, /start — the Start command (models/telegram/Start.yaml, a
// MainCommand with `command: const start`). Inside the body `this` is
// DemoService*, bot() is the bot that received the command, `msg` is the
// boxpp::TgMessage (chatId, fromUser, text, command, args). The message is
// logged when the bot's log flags ask for it.

BOXPP_TG_MESSAGE(DemoService, boxpp::TgMessage msg, Start model)
{
  bot().sendMessage(msg.chatId, "Hello, @" + msg.fromUser + "! '" + getServiceName() + "' is online. Commands:" + boxpp::tgMenuText(bot().menu()));
}
