#include "generated/cpp/service/DemoService/endpoints/HttpAdminGetNotes.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::HttpResult;

// GET /notes on the `admin` HTTP server — SQL storage, read side. Declared in
// the spec as `http/admin/get/notes` with `authorization: api_key`. Returns
// every stored note as a NoteList — the storage reads the whole result set
// into the list model in one step.

// clang-format off
BOXPP_HTTP(DemoService)
// clang-format on
{
  return HttpResult<NoteList>(demo::storage::listNotes(*this));
}
