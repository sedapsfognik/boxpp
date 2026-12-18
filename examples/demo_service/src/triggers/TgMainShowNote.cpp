#include "generated/cpp/service/DemoService/endpoints/TgMainShowNote.hpp"

#include "service/DemoService.hpp"

// Bot `main`, /note <public_id> — the ShowNote command. The argument is
// validated as a uuid before this body runs; the note comes from the `notes`
// database (the same service call as GET /notes/{public_id} on the admin HTTP server).

BOXPP_TG_MESSAGE(DemoService, DemoService& service, boxpp::TgMessage msg, ShowNote model)
{
  service.getMainTgBot().sendMessage(msg.chatId, service.getNoteText(model.public_id()));
}
