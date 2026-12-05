#include "generated/cpp/service/DemoService/endpoints/HttpAdminPostNotes.hpp"
#include "src/storage/NotesStorage.hpp"

using boxpp::HttpResult;

// POST /notes on the `admin` HTTP server — SQL storage, write side. Declared in
// the spec as `http/admin/post/notes` with `authorization: api_key`; the body
// has already been validated as a CreateNoteRequest. The handler holds business
// logic only: it hands the model to the notes storage (PostgreSQL `notes`, plus
// an audit row in MySQL `audit`) and returns what the database stored.

// clang-format off
BOXPP_HTTP(DemoService, CreateNoteRequest, body)
// clang-format on
{
  return HttpResult<Note>(demo::storage::createNote(*this, *body));
}
