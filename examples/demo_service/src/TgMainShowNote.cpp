#include "generated/cpp/service/DemoService/endpoints/TgMainShowNote.hpp"

#include "src/storage/NotesStorage.hpp"

// Bot `main`, /note <public_id> — the ShowNote command. The argument is
// validated as a uuid before this body runs; the note comes from the `notes`
// database (the same storage call as GET /notes/{public_id} on the admin HTTP server).

BOXPP_TG_MESSAGE(DemoService, ShowNote, msg)
{
  const std::optional<boxpp::CreateResult<Note>> found = demo::storage::findNote(*this, model.public_id());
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
  bot().sendMessage(msg.chatId, "#" + std::to_string(note.id().value()) + (note.pinned() ? " (pinned)" : "") + ": " + note.text().value());
}
