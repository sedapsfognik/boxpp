#include "generated/cpp/service/DemoService/endpoints/PostPrivateNotes.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::HttpResult;

// SQL storage, write side. Declared in the spec as `post/private/notes` on the
// `admin` HTTP server with `authorization: api_key`; the body has already been
// validated as a CreateNoteRequest. The handler holds business logic only: it
// hands the model to the notes storage (PostgreSQL `notes`, plus an audit row
// in MySQL `audit`) and returns what the database stored.

// clang-format off
BOXPP_POST(DemoService, "/private/notes", CreateNoteRequest, body)
// clang-format on
{
  return HttpResult<Note>(demo::storage::createNote(*this, *body));
}
