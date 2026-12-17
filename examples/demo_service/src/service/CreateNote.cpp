#include "service/DemoService.hpp"

// The notes are stored in PostgreSQL `notes` (an audit row in MySQL `audit` each), counted in Redis
// `cache`, all through the storage (src/storage/DemoStorage). A storage failure answers as
// boxpp::asServiceError maps its type: a database that is down or busy Unavailable (retried as a
// message), a stored note its model refuses Internal; a note that isn't there is NotFound.

boxpp::ServiceResult<Note> DemoService::createNote(const CreateNoteRequest& request) noexcept
{
  return boxpp::ServiceResult<Note>::of(storage_.createNote(request));
}
