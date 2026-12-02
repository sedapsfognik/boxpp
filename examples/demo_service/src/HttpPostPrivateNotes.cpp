#include "generated/cpp/service/DemoService/endpoints/PostPrivateNotes.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::HttpResult;

// SQL storage, write side. Declared in the spec as `post/private/notes` with
// `authorization: api_key`; the body has already been validated as a
// CreateNoteRequest. The handler holds business logic only: it hands the model
// to the notes storage and returns what the database stored. Which database
// (PostgreSQL or MySQL) is decided by the settings, not here.

// clang-format off
BOXPP_POST(DemoService, "/private/notes", CreateNoteRequest, body)
// clang-format on
{
  if (!demo::storage::hasNotesDatabase(*this))
  {
    return HttpResult<Note>(Pistache::Http::Code::Service_Unavailable,
                            std::string("no database configured: add a 'postgres' or 'db' settings section"));
  }
  return HttpResult<Note>(demo::storage::createNote(*this, *body));
}
