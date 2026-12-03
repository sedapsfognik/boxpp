#include "generated/cpp/service/DemoService/endpoints/HttpAdminGetNotesPublicId.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::HttpResult;

// GET /notes/{public_id} on the `admin` HTTP server: derived types in a path
// and a header. Declared in the spec as `http/admin/get/notes/{public_id}`: the
// generated route validates X-Request-Id (models/http_headers/X-Request-Id.yaml,
// type uuid) and the path's public_id (models/requests/NoteRef.yaml, type uuid)
// before this body runs — anything that is not a UUID is answered with 400.
// Here query->public_id() is already a boxpp::Uuid, which is exactly what the
// storage asks for.

// clang-format off
BOXPP_HTTP(DemoService, HttpDemoGetNoteHeaders, headers, NoteRef, query)
// clang-format on
{
  auto found = demo::storage::findNote(*this, query->public_id());
  if (!found)
  {
    return HttpResult<Note>(Pistache::Http::Code::Not_Found, "no note with public id " + query->public_id().value());
  }
  return HttpResult<Note>(std::move(*found));
}
