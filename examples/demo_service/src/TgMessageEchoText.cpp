#include "generated/cpp/service/DemoService/endpoints/TgMessageEchoText.hpp"

// Typed Telegram message handler (declared in the spec as
// tgbot/message/EchoText with `application/sss: EchoText`). The inbound chat
// text is parsed as a space-separated string and validated into an EchoText
// model OUTSIDE this body by the generated dispatch — this body only runs
// once the message has parsed+validated, so `model` is ready to use and `msg`
// carries chatId/fromUser/text.

// clang-format off
BOXPP_TG_MESSAGE(DemoService, EchoText, msg)
// clang-format on
{
  getTgBot().sendMessage(msg.chatId, "echo: " + model.text());
}
