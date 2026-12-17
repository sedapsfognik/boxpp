#include "generated/cpp/models/rmq/NoteStoredValidator.hpp"
#include "service/DemoService.hpp"

#include <boxpp/service/ServiceErrors.hpp>

boxpp::ServiceResult<NoteStored> DemoService::storeNote(const CreateNoteRequest& request) noexcept
{
  const boxpp::ServiceResult<Note> stored = createNote(request);
  if (!stored.value)
  {
    return boxpp::ServiceResult<NoteStored>::ofError(stored.error.value_or(boxpp::internal("the note was not stored")));
  }

  return boxpp::ServiceResult<NoteStored>::of(NoteStoredValidator::create(*stored.value));
}
