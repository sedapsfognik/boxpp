#include "generated/cpp/service/DemoService/endpoints/RmqDemoEventsNoteStored.hpp"

#include "service/DemoService.hpp"

// Queue demo_events, message NoteStored — a DemoEvent with
// `event: const note_stored`. Counts the stored notes in the `cache` Redis
// (DemoService::noteStored); a failure nacks the message.

BOXPP_RMQ(DemoService, DemoService& service, NoteStored body)
{
  return Result::of(service.noteStored(*body));
}
