#include "generated/cpp/service/DemoService/endpoints/TgSupportLatestNotes.hpp"

#include "service/DemoService.hpp"

// Bot `support`, /notes <limit> — the LatestNotes command. The limit is
// validated (1–20) before this body runs; the notes come from the `notes`
// database, newest first.

BOXPP_TG_MESSAGE(DemoService, DemoService& service, boxpp::TgMessage msg, LatestNotes model)
{
  service.getSupportTgBot().sendMessage(msg.chatId, service.getLatestNotesText(model.limit()));
}
