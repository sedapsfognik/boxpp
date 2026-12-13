#pragma once

// Notes storage — the one door to the demo's tables.
//
// Nothing here throws: sqlpp11's exceptions are caught in NotesStorage.cpp,
// around each function's own queries, and come back as the result's error.
//
// Models in, models out. The notes live in the `notes` PostgreSQL database;
// every stored note is also recorded in the `audit` MySQL database. Both are
// resources the service spec declares and owns: their tables come from the
// migrations in db/<resource>/migrations (applied by Terraform locally, by the
// deploy's migration step elsewhere), and the sqlpp11 table classes are
// generated from those migrations at build time. The handlers in src/ call
// these functions and never see SQL.

#include "generated/cpp/models/Note.hpp"
#include "generated/cpp/models/NoteList.hpp"
#include "generated/cpp/models/requests/CreateNoteRequest.hpp"
#include "generated/cpp/service/DemoService/DemoService.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/types/Uuid.hpp>

namespace demo::storage
{

/// INSERTs the note with a new public id, records it in the audit table and
/// returns it as stored: with its generated id and the database's created_at.
boxpp::CreateResult<Note> createNote(DemoService& service, const CreateNoteRequest& request) noexcept;

/// Every stored note, oldest first.
boxpp::CreateResult<NoteList> listNotes(DemoService& service) noexcept;

/// The newest `limit` notes, newest first.
boxpp::CreateResult<NoteList> latestNotes(DemoService& service, std::uint32_t limit) noexcept;

/// The note with this public id; nullopt when there is none.
std::optional<boxpp::CreateResult<Note>> findNote(DemoService& service, const boxpp::Uuid& publicId) noexcept;

} // namespace demo::storage
