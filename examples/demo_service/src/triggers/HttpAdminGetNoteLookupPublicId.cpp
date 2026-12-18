#include "generated/cpp/service/DemoService/endpoints/HttpAdminGetNoteLookupPublicId.hpp"

#include "service/DemoService.hpp"

// GET /note-lookup/{public_id} on the `admin` HTTP server: a read another service makes. Declared in the
// spec as `200: json::optional<Note>`, so no note is an answer, not an error: 200 with null
// (Result::of answers the optional as it is). The calling service's generated client gives it back as a
// std::optional<Note>, which its TRY keeps and its OR_404 turns into its own 404.

BOXPP_HTTP(DemoService, DemoService& service, NoteRef query)
{
  return Result::of(service.getNoteLookup(query->publicId()));
}
