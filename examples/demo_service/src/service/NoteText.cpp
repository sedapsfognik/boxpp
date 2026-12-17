#include "service/DemoService.hpp"

#include <string>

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
