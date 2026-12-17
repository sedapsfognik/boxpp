#include "generated/cpp/service/DemoService/endpoints/HttpAdminGetNotes.hpp"

#include "service/DemoService.hpp"

// GET /notes on the `admin` HTTP server — SQL storage, read side. Declared in
// the spec as `http/admin/get/notes`, with `auth: key(header x-api-key)`. Answers
// every stored note as a NoteList.

BOXPP_HTTP(DemoService, DemoService& service)
{
  return Result::of(service.listNotes());
}
