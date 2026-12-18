#include "generated/cpp/service/DemoService/endpoints/TgMainSay.hpp"

#include "service/DemoService.hpp"

// Bot `main`, /say <text…> — the Say command. Its one field is a string, so it
// takes the rest of the line: "/say hello  there" gives "hello  there". The
// text is validated (1–4096 characters) before this body runs; "/say" alone is
// answered with the error and the usage. The reply goes through the service's
// accessor of the key's bot (tgbot/main/… → getMainTgBot()).

BOXPP_TG_MESSAGE(DemoService, DemoService& service, boxpp::TgMessage msg, Say model)
{
  service.getMainTgBot().sendMessage(msg.chatId, model.text());
}
