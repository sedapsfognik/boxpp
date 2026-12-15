#include "generated/cpp/service/DemoService/endpoints/HttpAdminGetNotes.hpp"

#include "DemoService.hpp"

// GET /notes on the `admin` HTTP server — SQL storage, read side. Declared in
// the spec as `http/admin/get/notes` with `authorization: api_key`. Answers
// every stored note as a NoteList.

BOXPP_HTTP(DemoService, DemoService& service)
{
  return Result::of(service.listNotes());
}
