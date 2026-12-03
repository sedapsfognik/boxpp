#include "generated/cpp/service/DemoService/endpoints/RmqDemoEventsNoteStored.hpp"

#include <spdlog/spdlog.h>

#include <string>

// Queue demo_events, message NoteStored — a DemoEvent with
// `event: const note_stored`. Counts the stored notes in the `cache` Redis;
// a Redis error nacks the message.

// clang-format off
BOXPP_RMQ(DemoService, NoteStored, body)
// clang-format on
{
  try
  {
    const long long count = cacheRedis().getClient().incr("demo:notes_stored");
    spdlog::info("[demo] note #{} stored — {} so far", body->note()->id().value(), count);
  }
  catch (const sw::redis::Error& e)
  {
    return boxpp::RmqAck::makeError(std::string("redis 'cache' INCR demo:notes_stored failed: ") + e.what());
  }
  return boxpp::RmqAck::ok();
}
