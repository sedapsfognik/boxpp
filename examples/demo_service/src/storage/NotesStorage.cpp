#include "src/storage/NotesStorage.hpp"

#include "generated/cpp/models/NoteListValidator.hpp"
#include "generated/cpp/models/NoteValidator.hpp"
#include "generated/cpp/models/requests/CreateNoteRequestValidator.hpp"

// Generated at build time from db/notes/schema.sql and db/audit/schema.sql (the
// snapshots of the migrations in db/*/migrations): db::notes::Notes, db::audit::NoteAudit.
#include "db/audit.h"
#include "db/notes.h"

#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/adapters/sql/PostgresSqlppResultReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowWriter.hpp>
#include <boxpp/service/databases/MysqlClient.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <spdlog/spdlog.h>
#include <sqlpp11/sqlpp11.h>

// Every function catches sqlpp11, which throws, around its own queries (`try // nothrow:
// sqlpp11`) and answers what it threw as "database error: …".

namespace demo::storage
{

namespace
{

const std::string notesNotConnected = "PostgreSQL 'notes' is not connected";

std::string databaseError(const std::exception& error) noexcept
{
  return std::string("database error: ") + error.what();
}

/// The stored row with this id, read into a Note; nullopt when there is none.
/// sqlpp11 throws: called inside a `try`.
std::optional<boxpp::CreateResult<Note>> readNote(sqlpp::postgresql::connection& connection, const db::notes::Notes& notes, const std::int64_t id)
{
  auto rows      = connection(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.id == id));
  const auto row = rows.begin();
  if (row == rows.end())
  {
    return std::nullopt;
  }
  boxpp::PostgresSqlppRowReader reader(*row);
  return NoteValidator::create(reader);
}

/// INSERTs the note with a new public id into the `notes` database and reads it back.
boxpp::CreateResult<Note> storeNote(DemoService& service, const CreateNoteRequest& request) noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> connection = service.notesPostgres().acquireConnection();
  if (!connection)
  {
    return boxpp::CreateResult<Note>{nullptr, notesNotConnected};
  }
  try // nothrow: sqlpp11
  {
    const db::notes::Notes notes{};

    // The request's fields (text, pinned, attachment, remind_in) come from
    // the model; the public id is the service's, created here.
    boxpp::PostgresSqlppRowWriter writer(**connection, notes);
    writer.setStringField("public_id", boxpp::generateUuid().value());
    const boxpp::WriteResult<> written = CreateNoteRequestValidator::write(request, writer);
    if (written.error)
    {
      return boxpp::CreateResult<Note>{nullptr, "failed to store the note: " + *written.error};
    }
    if (!written.id || *written.id <= 0)
    {
      return boxpp::CreateResult<Note>{nullptr, "failed to store the note: the database returned no row id"};
    }

    // Read it back: id and created_at are the database's.
    std::optional<boxpp::CreateResult<Note>> stored = readNote(**connection, notes, *written.id);
    if (!stored)
    {
      return boxpp::CreateResult<Note>{nullptr, "stored note " + std::to_string(*written.id) + " was not found"};
    }
    return std::move(*stored);
  }
  catch (const std::exception& error)
  {
    return boxpp::CreateResult<Note>{nullptr, databaseError(error)};
  }
}

/// Records in the `audit` database that the note was created; why it couldn't, or nullopt.
std::optional<std::string> auditCreated(DemoService& service, const std::string& publicId) noexcept
{
  std::optional<boxpp::MysqlConnectionGuard> connection = service.auditMysql().acquireConnection();
  if (!connection)
  {
    return "MySQL 'audit' is not connected";
  }
  try // nothrow: sqlpp11
  {
    const db::audit::NoteAudit audit{};
    (**connection)(sqlpp::insert_into(audit).set(audit.notePublicId = publicId, audit.action = "created"));
    return std::nullopt;
  }
  catch (const std::exception& error)
  {
    return databaseError(error);
  }
}

} // namespace

boxpp::CreateResult<Note> createNote(DemoService& service, const CreateNoteRequest& request) noexcept
{
  const boxpp::CreateResult<Note> stored = storeNote(service, request);
  if (!stored.model)
  {
    return stored;
  }

  // The audit trail is another database. The note is stored either way; a
  // failed audit write is logged, not returned.
  const std::string publicId                    = stored.model->public_id().value();
  const std::optional<std::string> auditFailure = auditCreated(service, publicId);
  if (auditFailure)
  {
    spdlog::error("[demo] note {} stored, but writing its audit row to mysql 'audit' failed: {}", publicId, *auditFailure);
  }
  return stored;
}

boxpp::CreateResult<NoteList> listNotes(DemoService& service) noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> connection = service.notesPostgres().acquireConnection();
  if (!connection)
  {
    return boxpp::CreateResult<NoteList>{nullptr, notesNotConnected};
  }
  try // nothrow: sqlpp11
  {
    const db::notes::Notes notes{};
    boxpp::PostgresSqlppResultReader reader((**connection)(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.asc())));
    return NoteListValidator::create(reader);
  }
  catch (const std::exception& error)
  {
    return boxpp::CreateResult<NoteList>{nullptr, databaseError(error)};
  }
}

boxpp::CreateResult<NoteList> latestNotes(DemoService& service, const std::uint32_t limit) noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> connection = service.notesPostgres().acquireConnection();
  if (!connection)
  {
    return boxpp::CreateResult<NoteList>{nullptr, notesNotConnected};
  }
  try // nothrow: sqlpp11
  {
    const db::notes::Notes notes{};
    boxpp::PostgresSqlppResultReader reader(
      (**connection)(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.desc()).limit(limit)));
    return NoteListValidator::create(reader);
  }
  catch (const std::exception& error)
  {
    return boxpp::CreateResult<NoteList>{nullptr, databaseError(error)};
  }
}

std::optional<boxpp::CreateResult<Note>> findNote(DemoService& service, const boxpp::Uuid& publicId) noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> connection = service.notesPostgres().acquireConnection();
  if (!connection)
  {
    return boxpp::CreateResult<Note>{nullptr, notesNotConnected};
  }
  try // nothrow: sqlpp11
  {
    const db::notes::Notes notes{};
    auto rows      = (**connection)(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.publicId == publicId.value()));
    const auto row = rows.begin();
    if (row == rows.end())
    {
      return std::nullopt;
    }
    boxpp::PostgresSqlppRowReader reader(*row);
    return NoteValidator::create(reader);
  }
  catch (const std::exception& error)
  {
    return boxpp::CreateResult<Note>{nullptr, databaseError(error)};
  }
}

} // namespace demo::storage
