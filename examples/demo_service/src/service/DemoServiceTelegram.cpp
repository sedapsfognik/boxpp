#include "service/DemoService.hpp"

#include <cstdint>
#include <string>

// What the bots answer: the notes as text. A failure is answered by its message.

std::string DemoService::noteText(const boxpp::Uuid& publicId) noexcept
{
  const boxpp::ServiceResult<Note> found = findNote(publicId);
  if (!found.value)
  {
    return found.error ? "Could not show the note: " + found.error->message() : std::string("Could not show the note");
  }

  const Note& note = *found.value;
  return "#" + note.id().toString() + (note.pinned() ? " (pinned)" : "") + ": " + note.text().value();
}

std::string DemoService::latestNotesText(const std::uint32_t limit) noexcept
{
  const boxpp::ServiceResult<NoteList> notes = latestNotes(limit);
  if (!notes.value)
  {
    return notes.error ? "Could not read the notes: " + notes.error->message() : std::string("Could not read the notes");
  }

  if (notes.value->items().empty())
  {
    return "No notes yet.";
  }

  std::string text = "Latest notes:";
  for (const Note& note : notes.value->items())
  {
    text += "\n#" + note.id().toString() + " " + note.public_id().value() + ": " + note.text().value();
  }

  return text;
}
