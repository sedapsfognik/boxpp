#include "generated/cpp/service/DemoService/endpoints/TgMainText.hpp"

#include "service/DemoService.hpp"

// Bot `main`, plain text (tgbot/main/text) — any message that is not a
// command, parsed and validated as an EchoText (its one string field takes the
// whole text) before this body runs.

BOXPP_TG_MESSAGE(DemoService, DemoService& service, boxpp::TgMessage msg, EchoText model)
{
  service.getMainTgBot().sendMessage(msg.chatId, "echo: " + model.text());
}
