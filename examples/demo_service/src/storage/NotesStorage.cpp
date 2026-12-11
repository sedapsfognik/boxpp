#include "src/storage/NotesStorage.hpp"

#include "generated/cpp/models/NoteListValidator.hpp"
#include "generated/cpp/models/NoteValidator.hpp"
#include "generated/cpp/models/requests/CreateNoteRequestValidator.hpp"

// Generated at build time from db/notes/schema.sql and db/audit/schema.sql (the
// snapshots of the migrations in db/*/migrations): db::notes::Notes, db::audit::NoteAudit.
#include "db/audit.h"
#include "db/notes.h"

#include <exception>
#include <string>

#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_result_reader.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_reader.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_writer.hpp>
#include <boxpp/service/MysqlClient.hpp>
#include <boxpp/service/PostgresClient.hpp>
#include <spdlog/spdlog.h>
#include <sqlpp11/sqlpp11.h>

namespace demo::storage
{

namespace
{

template<typename T>
boxpp::CreateResult<T> failure(std::string message) noexcept
{
  return {nullptr, std::move(message)};
}

/// Runs fn() — the sqlpp11 calls, which throw — and turns what it
/// throws into onError("database error: …"). The one place this storage catches.
template<typename Fn, typename OnError>
auto guarded(Fn&& fn, OnError&& onError) noexcept -> decltype(onError(std::string()))
{
  try // nothrow: sqlpp11
  {
    return fn();
  }
  catch (const std::exception& e)
  {
    return onError(std::string("database error: ") + e.what());
  }
}

/// The first row of a query's result, or nullptr when there is none (sqlpp11's
/// front() on an empty result is undefined). Called inside guarded().
template<typename Rows>
auto firstRow(Rows& rows) -> decltype(&*rows.begin())
{
  auto it = rows.begin();
  return it == rows.end() ? nullptr : &*it;
}

/// The stored row with this id, read into a Note.
/// Called inside guarded(): sqlpp11 throws.
std::optional<boxpp::CreateResult<Note>> readNote(sqlpp::postgresql::connection& conn, const db::notes::Notes& notes, std::int64_t id)
{
  auto rows             = conn(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.id == id));
  const auto* const row = firstRow(rows);
  if (!row)
  {
    return std::nullopt;
  }
  boxpp::PostgresSqlppRowReader reader(*row);
  return NoteValidator::create(reader);
}

constexpr const char* kNotesDown = "PostgreSQL 'notes' is not connected";

} // namespace

boxpp::CreateResult<Note> createNote(DemoService& service, const CreateNoteRequest& request) noexcept
{
  auto stored = guarded(
    [&]() -> boxpp::CreateResult<Note>
    {
      auto conn = service.notesPostgres().acquireConnection();
      if (!conn)
      {
        return failure<Note>(kNotesDown);
      }
      const db::notes::Notes notes{};

      // The request's fields (text, pinned, attachment, remind_in) come from
      // the model; the public id is the service's, created here.
      boxpp::PostgresSqlppRowWriter writer(**conn, notes);
      writer.setStringField("public_id", boxpp::generateUuid().value());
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
      auto row = readNote(**conn, notes, *written.id);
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
  const std::string publicId = stored.model->public_id().value();
  const auto audited         = guarded(
    [&]() -> std::optional<std::string>
    {
      auto conn = service.auditMysql().acquireConnection();
      if (!conn)
      {
        return std::optional<std::string>("MySQL 'audit' is not connected");
      }
      const db::audit::NoteAudit audit{};
      (**conn)(sqlpp::insert_into(audit).set(audit.notePublicId = publicId, audit.action = "created"));
      return std::nullopt;
    },
    [](std::string message) -> std::optional<std::string>
    {
      return message;
    });
  if (audited)
  {
    spdlog::error("[demo] note {} stored, but writing its audit row to mysql 'audit' failed: {}", publicId, *audited);
  }
  return stored;
}

boxpp::CreateResult<NoteList> listNotes(DemoService& service) noexcept
{
  return guarded(
    [&]() -> boxpp::CreateResult<NoteList>
    {
      auto conn = service.notesPostgres().acquireConnection();
      if (!conn)
      {
        return failure<NoteList>(kNotesDown);
      }
      const db::notes::Notes notes{};
      boxpp::PostgresSqlppResultReader reader((**conn)(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.asc())));
      return NoteListValidator::create(reader);
    },
    failure<NoteList>);
}

boxpp::CreateResult<NoteList> latestNotes(DemoService& service, std::uint32_t limit) noexcept
{
  return guarded(
    [&]() -> boxpp::CreateResult<NoteList>
    {
      auto conn = service.notesPostgres().acquireConnection();
      if (!conn)
      {
        return failure<NoteList>(kNotesDown);
      }
      const db::notes::Notes notes{};
      boxpp::PostgresSqlppResultReader reader(
        (**conn)(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.desc()).limit(limit)));
      return NoteListValidator::create(reader);
    },
    failure<NoteList>);
}

std::optional<boxpp::CreateResult<Note>> findNote(DemoService& service, const boxpp::Uuid& publicId) noexcept
{
  return guarded(
    [&]() -> std::optional<boxpp::CreateResult<Note>>
    {
      auto conn = service.notesPostgres().acquireConnection();
      if (!conn)
      {
        return failure<Note>(kNotesDown);
      }
      const db::notes::Notes notes{};
      auto rows             = (**conn)(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.publicId == publicId.value()));
      const auto* const row = firstRow(rows);
      if (!row)
      {
        return std::nullopt;
      }
      boxpp::PostgresSqlppRowReader reader(*row);
      return NoteValidator::create(reader);
    },
    [](std::string message) -> std::optional<boxpp::CreateResult<Note>>
    {
      return failure<Note>(std::move(message));
    });
}

} // namespace demo::storage
