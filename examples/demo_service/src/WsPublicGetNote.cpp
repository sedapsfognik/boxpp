#include "generated/cpp/service/DemoService/endpoints/WsPublicGetNote.hpp"

#include "storage/DemoStorage.hpp"

// WebSocket server `public`, message GetNote — a PublicMessage with
// `type_id: const 2`: the same connection as Echo, another type_id. Declared in
// the spec as `ws/public/GetNote`; clients send
// {"type_id": 2, "id": …, "data": {"public_id": "…"}} and get the Note back, or
// error 404 for an unknown public id.

BOXPP_WS(DemoService, GetNote body)
{
  demo::DemoStorage storage(*this);
  std::optional<boxpp::CreateResult<Note>> found = storage.findNote(body->public_id());
  if (!found)
  {
    return boxpp::WsResult<Note>::makeError("no note with public id " + body->public_id().value(), 404);
  }
  if (!found->model)
  {
    return boxpp::WsResult<Note>::makeError(found->error.value_or("database error"), 500);
  }
  return boxpp::WsResult<Note>(std::move(found->model));
}
