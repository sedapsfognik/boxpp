#include "generated/cpp/service/DemoService/endpoints/HttpAdminGetNotesPublicId.hpp"

#include "service/DemoService.hpp"

// GET /notes/{public_id} on the `admin` HTTP server: derived types in a path
// and a header. Declared in the spec as `http/admin/get/notes/{public_id}`: the
// generated route validates x-request-id (models/http_headers/x-request-id.yaml,
// type uuid) and the path's public_id (models/requests/NoteRef.yaml, type uuid)
// before this body runs — anything that is not a UUID is answered with 400.
// Here query->public_id() is already a boxpp::Uuid. A NotFound failure is the
// 404 the spec declares (Result::of; its message and code in the Error).

BOXPP_HTTP(DemoService, DemoService& service, HttpDemoGetNoteHeaders headers, NoteRef query)
{
  return Result::of(service.findNote(query->public_id()));
}
