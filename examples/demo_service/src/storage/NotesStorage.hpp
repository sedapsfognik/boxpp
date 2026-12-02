#pragma once

// Notes storage — the one door to the notes table.
//
// Models in, models out; the backend is invisible to callers. It is PostgreSQL
// when the service's `postgres` settings section is configured, otherwise
// MySQL (`db`). The handlers in src/ call these functions and never see SQL.

#include "generated/cpp/models/Note.hpp"
#include "generated/cpp/models/NoteList.hpp"
#include "generated/cpp/models/requests/CreateNoteRequest.hpp"

#include <boxpp/model/model_validator.hpp>
#include <boxpp/service/BaseService.hpp>
#include <boxpp/types/uuid.hpp>

#include <optional>

namespace demo::storage
{

/// True when a database (PostgreSQL or MySQL) is configured.
bool hasNotesDatabase(const boxpp::BaseService& service);

/// The configured database's name, for logs: "PostgreSQL", "MySQL" or "none".
const char* notesDatabaseName(const boxpp::BaseService& service);

/// Creates the notes table if it does not exist. Returns an error message on failure.
std::optional<std::string> ensureNotesTable(boxpp::BaseService& service);

/// INSERTs the note with a new public id and returns it as stored: with its
/// generated id and the database's created_at.
boxpp::CreateResult<Note> createNote(boxpp::BaseService& service, const CreateNoteRequest& request);

/// Every stored note, oldest first.
boxpp::CreateResult<NoteList> listNotes(boxpp::BaseService& service);

/// The note with this public id; nullopt when there is none.
std::optional<boxpp::CreateResult<Note>> findNote(boxpp::BaseService& service, const boxpp::Uuid& publicId);

} // namespace demo::storage
