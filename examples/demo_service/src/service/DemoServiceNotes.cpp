#include "generated/cpp/models/rmq/NoteStoredValidator.hpp"
#include "generated/cpp/models/storage/CounterData.hpp"
#include "service/DemoService.hpp"

#include <cstdint>
#include <optional>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <spdlog/spdlog.h>

// The notes: stored in PostgreSQL `notes` (an audit row in MySQL `audit` each), counted in Redis
// `cache`, all through the storage (src/storage/DemoStorage). A storage failure answers as
// boxpp::asServiceError maps its type: a database that is down or busy Unavailable (retried as a
// message), a stored note its model refuses Internal; a note that isn't there is NotFound.

boxpp::ServiceResult<Note> DemoService::createNote(const CreateNoteRequest& request) noexcept
{
  return boxpp::ServiceResult<Note>::of(storage_.createNote(request));
}

boxpp::ServiceResult<NoteStored> DemoService::storeNote(const CreateNoteRequest& request) noexcept
{
  const boxpp::ServiceResult<Note> stored = createNote(request);
  if (!stored.value)
  {
    return boxpp::ServiceResult<NoteStored>::ofError(stored.error.value_or(boxpp::internal("the note was not stored")));
  }

  return boxpp::ServiceResult<NoteStored>::of(NoteStoredValidator::create(*stored.value));
}

boxpp::ServiceResult<void> DemoService::noteStored(const NoteStored& event) noexcept
{
  const boxpp::StorageResult<CounterData> counted = storage_.countStoredNote();
  const CounterData* const count                  = boxpp::valueOf(counted);
  if (!count)
  {
    return boxpp::ServiceResult<void>::ofError(boxpp::asServiceError(boxpp::errorOf(counted)));
  }

  spdlog::info("[demo] note #{} stored — {} so far", event.note().id().value(), count->value());
  return boxpp::ServiceResult<void>::of();
}

boxpp::ServiceResult<NoteList> DemoService::listNotes() noexcept
{
  return boxpp::ServiceResult<NoteList>::of(storage_.listNotes());
}

boxpp::ServiceResult<NoteList> DemoService::latestNotes(const std::uint32_t limit) noexcept
{
  return boxpp::ServiceResult<NoteList>::of(storage_.latestNotes(limit));
}

boxpp::ServiceResult<Note> DemoService::findNote(const boxpp::Uuid& publicId) noexcept
{
  const boxpp::StorageResult<std::optional<Note>> found = storage_.findNote(publicId);
  const std::optional<Note>* const note                 = boxpp::valueOf(found);
  if (!note)
  {
    return boxpp::ServiceResult<Note>::ofError(boxpp::asServiceError(boxpp::errorOf(found)));
  }

  if (!*note)
  {
    return boxpp::ServiceResult<Note>::ofError(boxpp::notFound("no note with public id " + publicId.value(), "NOTE_NOT_FOUND"));
  }

  return boxpp::ServiceResult<Note>::of(**note);
}
