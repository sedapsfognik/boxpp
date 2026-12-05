#include "generated/cpp/service/DemoService/endpoints/TgSupportWelcome.hpp"

// Bot `support`, /start — the Welcome command (a SupportCommand with
// `command: const start`). The support bot's family is its own: its /start is
// not the main bot's.

// clang-format off
BOXPP_TG_MESSAGE(DemoService, Welcome, msg)
// clang-format on
{
  bot().sendMessage(msg.chatId, "Support here, @" + msg.fromUser + ". Commands:" + boxpp::tgMenuText(bot().menu()));
}
