#include "generated/cpp/service/DemoService/endpoints/RmqDemoEventsNoteStored.hpp"

#include "src/storage/CounterStorage.hpp"

#include <spdlog/spdlog.h>

// Queue demo_events, message NoteStored — a DemoEvent with
// `event: const note_stored`. Counts the stored notes in the `cache` Redis
// (the counter storage); a Redis error nacks the message.

BOXPP_RMQ(DemoService, NoteStored, body)
{
  const demo::storage::Counted count = demo::storage::increment(*this, "demo:notes_stored");
  if (count.error)
  {
    return boxpp::RmqAck::makeError(*count.error);
  }
  spdlog::info("[demo] note #{} stored — {} so far", body->note().id().value(), count.value);
  return boxpp::RmqAck::ok();
}
