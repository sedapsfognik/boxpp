#include "generated/cpp/service/DemoService/endpoints/TgMainStart.hpp"

#include "service/DemoService.hpp"

#include <boxpp/service/telegram/TgReplies.hpp>

// Bot `main`, /start — the Start command (models/telegram/Start.yaml, a
// MainCommand with `command: const start`). `msg` is the boxpp::TgMessage
// (chatId, fromUser, text, command, args); service.getMainTgBot() is the bot that
// received it. The message is logged when the bot's log flags ask for it.

BOXPP_TG_MESSAGE(DemoService, DemoService& service, boxpp::TgMessage msg, Start model)
{
  boxpp::TgBotClient& mainTgBot = service.getMainTgBot();
  mainTgBot.sendMessage(msg.chatId,
                        "Hello, @" + msg.fromUser + "! '" + service.getServiceName() + "' is online. Commands:" + boxpp::tgMenuText(mainTgBot.menu()));
}
