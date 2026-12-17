#include "generated/cpp/service/DemoService/endpoints/RmqDemoCommandsStoreNote.hpp"

#include "service/DemoService.hpp"

// Queue demo_commands, message StoreNote — a DemoCommand with
// `type_id: const 2`: the same queue as EchoCommand, another type_id. The
// RabbitMQ twin of POST /notes (admin HTTP server): the same service call, then
// a NoteStored event to demo.events / demo.events.note_stored. A failure nacks
// the message (Result::of: Unavailable would requeue it).

BOXPP_RMQ(DemoService, DemoService& service, StoreNote body)
{
  return Result::of(service.storeNote(body->note()));
}
