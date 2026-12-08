#include "generated/cpp/service/DemoService/endpoints/WsPublicEcho.hpp"

#include "generated/cpp/models/EchoResponse.hpp"
#include "generated/cpp/models/EchoResponseValidator.hpp"

using boxpp::WsResult;

// WebSocket server `public`, message Echo — a PublicMessage with
// `type_id: const 1` (models/requests/Echo.yaml). Declared in the spec as
// `ws/public/Echo`; clients connect to ws://host:9002/public and send
// {"type_id": 1, "id": …, "data": {"text": "…"}}. The data is validated as an
// Echo before this body runs; the EchoResponse goes back with the same
// type_id and id.

BOXPP_WS(DemoService, Echo, body)
{
  return WsResult<EchoResponse>(EchoResponseValidator::create(body->text()).model);
}
