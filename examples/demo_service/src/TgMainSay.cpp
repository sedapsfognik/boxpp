#include "generated/cpp/service/DemoService/endpoints/TgMainSay.hpp"

// Bot `main`, /say <text…> — the Say command. Its one field is a string, so it
// takes the rest of the line: "/say hello  there" gives "hello  there". The
// text is validated (1–4096 characters) before this body runs; "/say" alone is
// answered with the error and the usage.

// clang-format off
BOXPP_TG_MESSAGE(DemoService, Say, msg)
// clang-format on
{
  bot().sendMessage(msg.chatId, model.text());
}
