#include "generated/cpp/service/DemoService/endpoints/WsAdminCreateNote.hpp"

#include "src/storage/NotesStorage.hpp"

// WebSocket server `admin`, message CreateNote — an AdminMessage with
// `type_id: const 2`, carrying the note as a CreateNoteRequest. The WebSocket
// twin of POST /notes (admin HTTP server): the same storage call, another transport.
// Replies with the stored Note.

BOXPP_WS(DemoService, CreateNote, body)
{
  boxpp::CreateResult<Note> stored = demo::storage::createNote(*this, body->note());
  if (!stored.model)
  {
    return boxpp::WsResult<Note>::makeError(stored.error.value_or("database error"), 500);
  }
  return boxpp::WsResult<Note>(std::move(stored.model));
}
