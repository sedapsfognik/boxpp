#include "service/DemoService.hpp"

#include <string>

std::string DemoService::getNoteText(const boxpp::Uuid& publicId) noexcept
{
  return getNoteTextOf(getNote(publicId));
}

std::string DemoService::getNoteTextOf(const boxpp::ServiceResult<Note>& found) noexcept
{
  if (!found.value)
  {
    return found.error ? "Could not show the note: " + found.error->message() : std::string("Could not show the note");
  }

  const Note& note = *found.value;
  return "#" + note.id().toString() + (note.pinned() ? " (pinned)" : "") + ": " + note.text().value();
}
