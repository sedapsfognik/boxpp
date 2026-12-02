#include "generated/cpp/service/DemoService/endpoints/GetPrivateNotes{public_id}.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::HttpResult;

// Derived types in a path and a header. Declared in the spec as
// `get/private/notes/{public_id}`: the generated route validates
// X-Request-Id (spec models/http_headers/X-Request-Id.yaml, type uuid) and the
// path's public_id (models/requests/NoteRef.yaml, type uuid) before this body
// runs — anything that is not a UUID is answered with 400. Here query->public_id()
// is already a boxpp::Uuid, which is exactly what the storage asks for.

// clang-format off
BOXPP_GET_WITH_PATH(DemoService, "/private/notes/:public_id",
                    HttpDemoGetNoteHeaders, headers,
                    NoteRef, query)
// clang-format on
{
  if (!demo::storage::hasNotesDatabase(*this))
  {
    return HttpResult<Note>(Pistache::Http::Code::Service_Unavailable,
                            std::string("no database configured: add a 'postgres' or 'db' settings section"));
  }

  auto found = demo::storage::findNote(*this, query->public_id());
  if (!found)
  {
    return HttpResult<Note>(Pistache::Http::Code::Not_Found, "no note with public id " + query->public_id().value());
  }
  return HttpResult<Note>(std::move(*found));
}
