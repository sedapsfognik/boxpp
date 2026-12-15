#include "generated/cpp/service/DemoService/endpoints/TgMainText.hpp"

// Bot `main`, plain text (tgbot/main/text) — any message that is not a
// command, parsed and validated as an EchoText (its one string field takes the
// whole text) before this body runs.

BOXPP_TG_MESSAGE(DemoService, boxpp::TgMessage msg, EchoText model)
{
  bot().sendMessage(msg.chatId, "echo: " + model.text());
}
