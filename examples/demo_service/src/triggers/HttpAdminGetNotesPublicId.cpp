#include "generated/cpp/service/DemoService/endpoints/HttpAdminGetNotesPublicId.hpp"

#include "service/DemoService.hpp"

// GET /notes/{public_id} on the `admin` HTTP server: derived types in a path
// and a header. Declared in the spec as `http/admin/get/notes/{public_id}`: the
// generated route validates x-request-id (models/http_headers/x-request-id.yaml,
// type uuid) and the path's public_id (models/requests/NoteRef.yaml, type uuid)
// before this body runs — anything that is not a UUID is answered with 400.
// Here query->publicId() is already a boxpp::Uuid. A read: no such note is 200
// with null (`200: json::optional<Note>`), and the caller decides whether that is
// an error (its TRY keeps the empty optional, its OR_404 answers its own 404).

BOXPP_HTTP(DemoService, DemoService& service, GetNoteHeaders headers, NoteRef query)
{
  return Result::of(service.getNoteLookup(query->publicId()));
}
