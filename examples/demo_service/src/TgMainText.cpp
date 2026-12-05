#include "generated/cpp/service/DemoService/endpoints/TgMainText.hpp"

// Bot `main`, plain text (tgbot/main/text) — any message that is not a
// command, parsed and validated as an EchoText (its one string field takes the
// whole text) before this body runs.

// clang-format off
BOXPP_TG_MESSAGE(DemoService, EchoText, msg)
// clang-format on
{
  bot().sendMessage(msg.chatId, "echo: " + model.text());
}
