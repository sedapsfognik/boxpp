#include "generated/cpp/service/DemoService/endpoints/TgSupportLatestNotes.hpp"

#include "storage/DemoStorage.hpp"

// Bot `support`, /notes <limit> — the LatestNotes command. The limit is
// validated (1–20) before this body runs; the notes come from the `notes`
// database, newest first.

BOXPP_TG_MESSAGE(DemoService, boxpp::TgMessage msg, LatestNotes model)
{
  demo::DemoStorage storage(*this);
  const boxpp::CreateResult<NoteList> notes = storage.latestNotes(model.limit());
  if (!notes.model)
  {
    bot().sendMessage(msg.chatId, "Could not read the notes: " + notes.error.value_or("database error"));
    return;
  }
  if (notes.model->items().empty())
  {
    bot().sendMessage(msg.chatId, "No notes yet.");
    return;
  }
  std::string text = "Latest notes:";
  for (const Note& note : notes.model->items())
  {
    text += "\n#" + note.id().toString() + " " + note.public_id().value() + ": " + note.text().value();
  }
  bot().sendMessage(msg.chatId, text);
}
