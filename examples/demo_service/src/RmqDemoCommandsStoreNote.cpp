#include "generated/cpp/service/DemoService/endpoints/RmqDemoCommandsStoreNote.hpp"

#include "storage/DemoStorage.hpp"

// Queue demo_commands, message StoreNote — a DemoCommand with
// `type_id: const 2`: the same queue as EchoCommand, another type_id. The
// RabbitMQ twin of POST /notes (admin HTTP server): the same storage call, then a
// NoteStored event to demo.events / demo.events.note_stored. A database error
// nacks the message.

BOXPP_RMQ(DemoService, StoreNote body)
{
  demo::DemoStorage storage(*this);
  const boxpp::CreateResult<Note> stored = storage.createNote(body->note());
  if (!stored.model)
  {
    return boxpp::RmqResult<NoteStored>::makeError(stored.error.value_or("database error"));
  }
  return boxpp::RmqResult<NoteStored>(NoteStoredValidator::create(*stored.model).model);
}
