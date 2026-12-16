#include "DemoService.hpp"
#include "generated/cpp/models/rmq/NoteStoredValidator.hpp"
#include "generated/cpp/models/storage/CounterData.hpp"

#include <cstdint>
#include <optional>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/Failures.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <spdlog/spdlog.h>

// The notes: stored in PostgreSQL `notes` (an audit row in MySQL `audit` each), counted in Redis
// `cache`, all through the storage (src/storage/DemoStorage). A storage failure answers as
// boxpp::asFailure maps its fault: a database that is down or busy Unavailable (retried as a
// message), a stored note its model refuses Internal; a note that isn't there is NotFound.

boxpp::Outcome<Note> DemoService::createNote(const CreateNoteRequest& request) noexcept
{
  return boxpp::Outcome<Note>::of(storage_.createNote(request));
}

boxpp::Outcome<NoteStored> DemoService::storeNote(const CreateNoteRequest& request) noexcept
{
  const boxpp::Outcome<Note> stored = createNote(request);
  if (!stored.value)
  {
    return boxpp::Outcome<NoteStored>::fail(stored.failure.value_or(boxpp::internal("the note was not stored")));
  }

  return boxpp::Outcome<NoteStored>::of(NoteStoredValidator::create(*stored.value));
}

boxpp::Outcome<void> DemoService::noteStored(const NoteStored& event) noexcept
{
  const boxpp::StorageResult<CounterData> counted = storage_.countStoredNote();
  const CounterData* const count                  = boxpp::valueOf(counted);
  if (!count)
  {
    return boxpp::Outcome<void>::fail(boxpp::asFailure(boxpp::failureOf(counted)));
  }

  spdlog::info("[demo] note #{} stored — {} so far", event.note().id().value(), count->value());
  return boxpp::Outcome<void>::of();
}

boxpp::Outcome<NoteList> DemoService::listNotes() noexcept
{
  return boxpp::Outcome<NoteList>::of(storage_.listNotes());
}

boxpp::Outcome<NoteList> DemoService::latestNotes(const std::uint32_t limit) noexcept
{
  return boxpp::Outcome<NoteList>::of(storage_.latestNotes(limit));
}

boxpp::Outcome<Note> DemoService::findNote(const boxpp::Uuid& publicId) noexcept
{
  const boxpp::StorageResult<std::optional<Note>> found = storage_.findNote(publicId);
  const std::optional<Note>* const note                 = boxpp::valueOf(found);
  if (!note)
  {
    return boxpp::Outcome<Note>::fail(boxpp::asFailure(boxpp::failureOf(found)));
  }

  if (!*note)
  {
    return boxpp::Outcome<Note>::fail(boxpp::notFound("no note with public id " + publicId.value(), "NOTE_NOT_FOUND"));
  }

  return boxpp::Outcome<Note>::of(**note);
}
