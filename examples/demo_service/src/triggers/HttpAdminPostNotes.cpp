#include "generated/cpp/service/DemoService/endpoints/HttpAdminPostNotes.hpp"

#include "service/DemoService.hpp"

// POST /notes on the `admin` HTTP server — SQL storage, write side. Declared in
// the spec as `http/admin/post/notes`, with `auth: key(header x-api-key)`; the body
// has already been validated as a CreateNoteRequest. The service stores it
// (PostgreSQL `notes`, plus an audit row in MySQL `audit`) and answers the note
// as the database stored it.

BOXPP_HTTP(DemoService, DemoService& service, CreateNoteRequest body)
{
  return Result::of(service.createNote(*body));
}
