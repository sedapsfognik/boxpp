#include "generated/cpp/service/DemoService/endpoints/TgSupportWelcome.hpp"

#include "service/DemoService.hpp"

#include <boxpp/service/telegram/TgReplies.hpp>

// Bot `support`, /start — the Welcome command (a SupportCommand with
// `command: const start`). The support bot's family is its own: its /start is
// not the main bot's.

BOXPP_TG_MESSAGE(DemoService, DemoService& service, boxpp::TgMessage msg, Welcome model)
{
  boxpp::TgBotClient& supportTgBot = service.getSupportTgBot();
  supportTgBot.sendMessage(msg.chatId, "Support here, @" + msg.fromUser + ". Commands:" + boxpp::tgMenuText(supportTgBot.menu()));
}
