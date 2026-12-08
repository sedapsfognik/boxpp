#include "generated/cpp/service/DemoService/endpoints/HttpAdminPostNotes.hpp"

#include "src/storage/NotesStorage.hpp"

// POST /notes on the `admin` HTTP server — SQL storage, write side. Declared in
// the spec as `http/admin/post/notes` with `authorization: api_key`; the body
// has already been validated as a CreateNoteRequest. The handler holds business
// logic only: it hands the model to the notes storage (PostgreSQL `notes`, plus
// an audit row in MySQL `audit`) and returns what the database stored.

BOXPP_HTTP(DemoService, CreateNoteRequest, body)
{
  return Result::ok(demo::storage::createNote(*this, *body));
}
