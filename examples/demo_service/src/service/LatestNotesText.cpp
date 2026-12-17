#include "service/DemoService.hpp"

#include <cstdint>
#include <string>

std::string DemoService::latestNotesText(const std::uint32_t limit) noexcept
{
  return latestNotesTextOf(latestNotes(limit));
}

std::string DemoService::latestNotesTextOf(const boxpp::ServiceResult<NoteList>& notes) noexcept
{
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
