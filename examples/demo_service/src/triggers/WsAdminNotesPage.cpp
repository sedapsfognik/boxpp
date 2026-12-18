#include "generated/cpp/service/DemoService/endpoints/WsAdminNotesPage.hpp"

#include "service/DemoService.hpp"

// WebSocket server `admin` (ws://host:9003/admin), message NotesPage — an
// AdminMessage with `type_id: const 1`. The admin family numbers its messages
// on its own, so 1 here is not the public server's Echo. Clients send
// {"type_id": 1, "data": {"limit": 10}} and get the newest notes back.

BOXPP_WS(DemoService, DemoService& service, NotesPage body)
{
  return Result::of(service.getLatestNotes(body->limit()));
}
