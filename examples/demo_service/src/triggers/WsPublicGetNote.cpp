#include "generated/cpp/service/DemoService/endpoints/WsPublicGetNote.hpp"

#include "service/DemoService.hpp"

// WebSocket server `public`, message GetNote — a PublicMessage with
// `type_id: const 2`: the same connection as Echo, another type_id. Declared in
// the spec as `ws/public/GetNote`; clients send
// {"type_id": 2, "id": …, "data": {"public_id": "…"}} and get the Note back, or
// error 404 for an unknown public id (a NotFound failure: WsResult::of).

BOXPP_WS(DemoService, DemoService& service, GetNote body)
{
  return Result::of(service.findNote(body->public_id()));
}
