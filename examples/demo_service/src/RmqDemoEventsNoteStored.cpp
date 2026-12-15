#include "generated/cpp/service/DemoService/endpoints/RmqDemoEventsNoteStored.hpp"

#include "storage/DemoStorage.hpp"

#include <spdlog/spdlog.h>

// Queue demo_events, message NoteStored — a DemoEvent with
// `event: const note_stored`. Counts the stored notes in the `cache` Redis
// (through DemoStorage); a Redis error nacks the message.

BOXPP_RMQ(DemoService, NoteStored body)
{
  demo::DemoStorage storage(*this);
  const boxpp::CreateResult<CounterData> count = storage.countStoredNote();
  if (!count.model)
  {
    return boxpp::RmqAck::makeError(count.error.value_or("redis error"));
  }
  spdlog::info("[demo] note #{} stored — {} so far", body->note().id().value(), count.model->value());
  return boxpp::RmqAck::ok();
}
