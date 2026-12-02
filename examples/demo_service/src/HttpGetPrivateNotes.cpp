#include "generated/cpp/service/DemoService/endpoints/GetPrivateNotes.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::HttpResult;

// SQL storage, read side. Declared in the spec as `get/private/notes` with
// `authorization: api_key`. Returns every stored note as a NoteList — the
// storage reads the whole result set into the list model in one step.

// clang-format off
BOXPP_GET(DemoService, "/private/notes")
// clang-format on
{
  if (!demo::storage::hasNotesDatabase(*this))
  {
    return HttpResult<NoteList>(Pistache::Http::Code::Service_Unavailable,
                                std::string("no database configured: add a 'postgres' or 'db' settings section"));
  }
  return HttpResult<NoteList>(demo::storage::listNotes(*this));
}
