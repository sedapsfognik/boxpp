#include "DemoService.hpp"
#include "generated/cpp/models/rmq/NoteStoredValidator.hpp"
#include "generated/cpp/models/storage/CounterData.hpp"

#include <cstdint>
#include <optional>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/Failures.hpp>
#include <spdlog/spdlog.h>

// The notes: stored in PostgreSQL `notes` (an audit row in MySQL `audit` each), counted in Redis
// `cache`, all through the storage (src/storage/DemoStorage). A storage error is an Internal
// failure (boxpp's 500, a WebSocket 500, a nacked message), as a note the database stored but its
// model refuses would be; a note that isn't there is NotFound.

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
  const boxpp::CreateResult<CounterData> count = storage_.countStoredNote();
  if (!count.model)
  {
    return boxpp::Outcome<void>::fail(boxpp::internal(count.error.value_or("redis error")));
  }

  spdlog::info("[demo] note #{} stored — {} so far", event.note().id().value(), count.model->value());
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
  const std::optional<boxpp::CreateResult<Note>> found = storage_.findNote(publicId);
  if (!found)
  {
    return boxpp::Outcome<Note>::fail(boxpp::notFound("no note with public id " + publicId.value(), "NOTE_NOT_FOUND"));
  }

  return boxpp::Outcome<Note>::of(*found);
}
