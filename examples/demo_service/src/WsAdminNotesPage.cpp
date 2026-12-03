#include "generated/cpp/service/DemoService/endpoints/WsAdminNotesPage.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::WsResult;

// WebSocket server `admin` (ws://host:9003/admin), message NotesPage — an
// AdminMessage with `type_id: const 1`. The admin family numbers its messages
// on its own, so 1 here is not the public server's Echo. Clients send
// {"type_id": 1, "data": {"limit": 10}} and get the newest notes back.

// clang-format off
BOXPP_WS(DemoService, NotesPage, body)
// clang-format on
{
  auto notes = demo::storage::latestNotes(*this, body->limit());
  if (!notes.model)
  {
    return WsResult<NoteList>::makeError(notes.error.value_or("database error"), 500);
  }
  return WsResult<NoteList>(std::move(notes.model));
}
