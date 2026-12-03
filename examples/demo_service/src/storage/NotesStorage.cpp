#include "src/storage/NotesStorage.hpp"

#include "generated/cpp/models/NoteListValidator.hpp"
#include "generated/cpp/models/NoteValidator.hpp"
#include "generated/cpp/models/requests/CreateNoteRequestValidator.hpp"
#include "src/storage/NotesTable.hpp"

#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_result_reader.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_reader.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_writer.hpp>

#include <sqlpp11/sqlpp11.h>
#include <spdlog/spdlog.h>

#include <exception>
#include <string>

namespace demo::storage
{

namespace
{

// notes — in the `notes` PostgreSQL database.
constexpr const char* kNotesSchema = "CREATE TABLE IF NOT EXISTS notes ("
                                     "  id         BIGSERIAL      PRIMARY KEY,"
                                     "  public_id  UUID           NOT NULL UNIQUE,"
                                     "  text       VARCHAR(1024)  NOT NULL,"
                                     "  pinned     BOOLEAN        NOT NULL,"
                                     "  attachment TEXT           NULL,"
                                     "  remind_in  BIGINT         NULL,"
                                     "  created_at TIMESTAMPTZ(3) NOT NULL DEFAULT now()"
                                     ")";

// note_audit — in the `audit` MySQL database.
constexpr const char* kAuditSchema = "CREATE TABLE IF NOT EXISTS note_audit ("
                                     "  id             BIGINT      NOT NULL AUTO_INCREMENT PRIMARY KEY,"
                                     "  note_public_id CHAR(36)    NOT NULL,"
                                     "  action         VARCHAR(16) NOT NULL,"
                                     "  at             DATETIME(3) NOT NULL DEFAULT CURRENT_TIMESTAMP(3)"
                                     ") DEFAULT CHARSET = utf8mb4";

template<typename T>
boxpp::CreateResult<T> failure(std::string message)
{
  return { nullptr, std::move(message) };
}

/// Runs fn(); a database exception becomes onError("database error: …").
template<typename Fn, typename OnError>
auto guarded(Fn&& fn, OnError&& onError) -> decltype(onError(std::string()))
{
  try
  {
    return fn();
  }
  catch (const std::exception& e)
  {
    return onError(std::string("database error: ") + e.what());
  }
}

/// The stored row with this id, read into a Note.
std::optional<boxpp::CreateResult<Note>> readNote(sqlpp::postgresql::connection& conn, const Notes& notes, int64_t id)
{
  auto rows = conn(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.id == id));
  if (rows.empty())
  {
    return std::nullopt;
  }
  boxpp::PostgresSqlppRowReader reader(rows.front());
  return NoteValidator::create(reader);
}

} // namespace

std::optional<std::string> ensureTables(DemoService& service)
{
  try
  {
    service.notesPostgres().acquireConnection()->execute(kNotesSchema);
  }
  catch (const std::exception& e)
  {
    return std::string("failed to create the notes table in postgres 'notes': ") + e.what();
  }
  try
  {
    service.auditMysql().acquireConnection()->execute(kAuditSchema);
  }
  catch (const std::exception& e)
  {
    return std::string("failed to create the note_audit table in mysql 'audit': ") + e.what();
  }
  return std::nullopt;
}

boxpp::CreateResult<Note> createNote(DemoService& service, const CreateNoteRequest& request)
{
  auto stored = guarded(
    [&]() -> boxpp::CreateResult<Note>
    {
      auto conn = service.notesPostgres().acquireConnection();
      const Notes notes{};

      // The request's fields (text, pinned, attachment, remind_in) come from
      // the model; the public id is the service's, created here.
      boxpp::PostgresSqlppRowWriter writer(*conn, notes);
      writer.setStringField("public_id", boxpp::Uuid::generate().value());
      const auto written = CreateNoteRequestValidator::write(request, writer);
      if (written.error)
      {
        return failure<Note>("failed to store the note: " + *written.error);
      }
      if (!written.id || *written.id <= 0)
      {
        return failure<Note>("failed to store the note: the database returned no row id");
      }

      // Read it back: id and created_at are the database's.
      auto row = readNote(*conn, notes, *written.id);
      if (!row)
      {
        return failure<Note>("stored note " + std::to_string(*written.id) + " was not found");
      }
      return std::move(*row);
    },
    failure<Note>);
  if (!stored.model)
  {
    return stored;
  }

  // The audit trail is another database. The note is stored either way; a
  // failed audit write is logged, not returned.
  try
  {
    auto conn = service.auditMysql().acquireConnection();
    const NoteAudit audit{};
    (*conn)(sqlpp::insert_into(audit).set(audit.notePublicId = stored.model->public_id().value(),
                                          audit.action       = "created"));
  }
  catch (const std::exception& e)
  {
    spdlog::error("[demo] note {} stored, but writing its audit row to mysql 'audit' failed: {}",
                  stored.model->public_id().value(),
                  e.what());
  }
  return stored;
}

boxpp::CreateResult<NoteList> listNotes(DemoService& service)
{
  return guarded(
    [&]() -> boxpp::CreateResult<NoteList>
    {
      auto conn = service.notesPostgres().acquireConnection();
      const Notes notes{};
      boxpp::PostgresSqlppResultReader reader(
        (*conn)(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.asc())));
      return NoteListValidator::create(reader);
    },
    failure<NoteList>);
}

std::optional<boxpp::CreateResult<Note>> findNote(DemoService& service, const boxpp::Uuid& publicId)
{
  return guarded(
    [&]() -> std::optional<boxpp::CreateResult<Note>>
    {
      auto conn = service.notesPostgres().acquireConnection();
      const Notes notes{};
      auto rows = (*conn)(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.publicId == publicId.value()));
      if (rows.empty())
      {
        return std::nullopt;
      }
      boxpp::PostgresSqlppRowReader reader(rows.front());
      return NoteValidator::create(reader);
    },
    [](std::string message) -> std::optional<boxpp::CreateResult<Note>>
    {
      return failure<Note>(std::move(message));
    });
}

} // namespace demo::storage
