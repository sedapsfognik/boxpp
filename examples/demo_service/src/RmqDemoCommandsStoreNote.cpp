#include "generated/cpp/service/DemoService/endpoints/RmqDemoCommandsStoreNote.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::RmqResult;

// Queue demo_commands, message StoreNote — a DemoCommand with
// `type_id: const 2`: the same queue as EchoCommand, another type_id. The
// RabbitMQ twin of POST /notes (admin HTTP server): the same storage call, then a
// NoteStored event to demo.events / demo.events.note_stored. A database error
// nacks the message.

// clang-format off
BOXPP_RMQ(DemoService, StoreNote, body)
// clang-format on
{
  auto stored = demo::storage::createNote(*this, *body->note());
  if (!stored.model)
  {
    return RmqResult<NoteStored>::makeError(stored.error.value_or("database error"));
  }
  return RmqResult<NoteStored>(NoteStoredValidator::create(stored.model).model);
}
