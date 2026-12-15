#include "generated/cpp/service/DemoService/endpoints/TgMainShowNote.hpp"

#include "storage/DemoStorage.hpp"

// Bot `main`, /note <public_id> — the ShowNote command. The argument is
// validated as a uuid before this body runs; the note comes from the `notes`
// database (the same storage call as GET /notes/{public_id} on the admin HTTP server).

BOXPP_TG_MESSAGE(DemoService, boxpp::TgMessage msg, ShowNote model)
{
  demo::DemoStorage storage(*this);
  const std::optional<boxpp::CreateResult<Note>> found = storage.findNote(model.public_id());
  if (!found)
  {
    bot().sendMessage(msg.chatId, "No note with public id " + model.public_id().value());
    return;
  }
  if (!found->model)
  {
    bot().sendMessage(msg.chatId, "Could not read the note: " + found->error.value_or("database error"));
    return;
  }
  const Note& note = *found->model;
  bot().sendMessage(msg.chatId, "#" + note.id().toString() + (note.pinned() ? " (pinned)" : "") + ": " + note.text().value());
}
