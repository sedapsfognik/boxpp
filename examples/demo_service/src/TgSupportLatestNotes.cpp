#include "generated/cpp/service/DemoService/endpoints/TgSupportLatestNotes.hpp"
#include "src/storage/NotesStorage.hpp"

// Bot `support`, /notes <limit> — the LatestNotes command. The limit is
// validated (1–20) before this body runs; the notes come from the `notes`
// database, newest first.

// clang-format off
BOXPP_TG_MESSAGE(DemoService, LatestNotes, msg)
// clang-format on
{
  auto notes = demo::storage::latestNotes(*this, model.limit());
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
  for (const auto& note : notes.model->items())
  {
    text += "\n#" + std::to_string(note.id().value()) + " " + note.public_id().value() + ": " + note.text().value();
  }
  bot().sendMessage(msg.chatId, text);
}
