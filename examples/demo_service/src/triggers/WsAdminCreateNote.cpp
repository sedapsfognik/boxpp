#include "generated/cpp/service/DemoService/endpoints/WsAdminCreateNote.hpp"

#include "service/DemoService.hpp"

// WebSocket server `admin`, message CreateNote — an AdminMessage with
// `type_id: const 2`, carrying the note as a CreateNoteRequest. The WebSocket
// twin of POST /notes (admin HTTP server): the same service call, another
// transport. Replies with the stored Note.

BOXPP_WS(DemoService, DemoService& service, CreateNote body)
{
  return Result::of(service.createNote(body->note()));
}
