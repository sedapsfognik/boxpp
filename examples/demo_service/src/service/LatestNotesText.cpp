#include "service/DemoService.hpp"

#include <cstdint>
#include <string>

std::string DemoService::getLatestNotesText(const std::uint32_t limit) noexcept
{
  return getLatestNotesTextOf(getLatestNotes(limit));
}

std::string DemoService::getLatestNotesTextOf(const boxpp::ServiceResult<NoteList>& notes) noexcept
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
