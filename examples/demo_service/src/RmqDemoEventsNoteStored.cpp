#include "generated/cpp/service/DemoService/endpoints/RmqDemoEventsNoteStored.hpp"

#include <cstdint>

#include <boxpp/service/RedisClient.hpp>
#include <spdlog/spdlog.h>

// Queue demo_events, message NoteStored — a DemoEvent with
// `event: const note_stored`. Counts the stored notes in the `cache` Redis.
// No try/catch: a Redis error is thrown, and BOXPP_RMQ logs it and nacks the message.

BOXPP_RMQ(DemoService, NoteStored, body)
{
  const std::int64_t count = cacheRedis().getClient().incr("demo:notes_stored");
  spdlog::info("[demo] note #{} stored — {} so far", body->note()->id().value(), count);
  return boxpp::RmqAck::ok();
}
