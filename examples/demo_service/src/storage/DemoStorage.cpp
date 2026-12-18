#include "storage/DemoStorage.hpp"

#include "generated/cpp/models/NoteListValidator.hpp"
#include "generated/cpp/models/NoteValidator.hpp"
#include "generated/cpp/models/requests/CreateNoteRequestValidator.hpp"
#include "generated/cpp/models/storage/CounterDataValidator.hpp"

// Generated at build time from db/notes/schema.sql and db/audit/schema.sql (the
// snapshots of the migrations in db/*/migrations): db::notes::Notes, db::audit::NoteAudit.
#include "db/audit.h"
#include "db/notes.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/adapters/sql/PostgresSqlppResultReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowWriter.hpp>
#include <boxpp/service/databases/MysqlClient.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <boxpp/service/databases/RedisClient.hpp>
#include <boxpp/service/storage/StorageErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/mysql/GuardedMysql.hpp>
#include <boxpp/service/storage/postgres/LentConnection.hpp>
#include <boxpp/service/storage/postgres/PostgresRows.hpp>
#include <boxpp/service/storage/redis/GuardedRedis.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <spdlog/spdlog.h>
#include <sqlpp11/sqlpp11.h>

namespace demo
{

namespace
{

const std::string notesDatabase    = "postgres 'notes'";
const std::string auditDatabase    = "mysql 'audit'";
const std::string notesTable       = "notes";
const std::string countersDatabase = "redis 'cache'";

// The Redis keys of the counters.
const std::string heartbeatsKey  = "demo:heartbeats";
const std::string notesStoredKey = "demo:notes_stored";

/// A note list read through its validator from a result.
template<typename Rows>
boxpp::StorageResult<NoteList> noteListFrom(Rows&& rows)
{
  boxpp::PostgresSqlppResultReader reader(std::forward<Rows>(rows));
  const boxpp::CreateResult<NoteList> made = NoteListValidator::read(reader);
  return made.model ? boxpp::StorageResult<NoteList>::of(*made.model)
                    : boxpp::StorageResult<NoteList>::ofError(boxpp::corrupt(notesTable, made.error.value_or("refused")));
}

/// INSERTs the note with a new public id into the `notes` database and reads it back: its id and
/// created_at are the database's.
boxpp::StorageResult<Note> storeNote(const boxpp::PostgresConnectionGuard::Lender& notesLender, const CreateNoteRequest& request) noexcept
{
  return boxpp::onLentConnection<Note>(
    notesDatabase,
    notesLender,
    [&request](sqlpp::postgresql::connection& connection)
    {
      const db::notes::Notes notes{};

      // The request's fields (text, pinned, attachment, remind_in) come from the
      // model; the public id is the service's, created here.
      boxpp::PostgresSqlppRowWriter writer(connection, notes);
      writer.setStringField("public_id", boxpp::generateUuid().value());
      const boxpp::WriteResult<> written = CreateNoteRequestValidator::write(request, writer);
      if (written.error)
      {
        return boxpp::StorageResult<Note>::ofError(boxpp::StorageErrorType::Rejected, "failed to store the note: " + *written.error);
      }

      if (!written.id || *written.id <= 0)
      {
        return boxpp::StorageResult<Note>::ofError(boxpp::StorageErrorType::Unavailable, "the database returned no row id for the note");
      }

      const boxpp::StorageResult<std::optional<Note>> stored =
        boxpp::firstModel<NoteValidator>(connection(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.id == *written.id)), notesTable);

      const std::optional<Note>* const note = boxpp::valueOf(stored);
      if (!note)
      {
        return boxpp::StorageResult<Note>::ofError(boxpp::errorOf(stored));
      }

      return *note ? boxpp::StorageResult<Note>::of(**note)
                   : boxpp::StorageResult<Note>::ofError(boxpp::StorageErrorType::Unavailable, "stored note " + std::to_string(*written.id) + " was not found");
    });
}

/// Records in the `audit` database that the note was created.
boxpp::StorageResult<void> auditCreated(DemoServiceBase& service, const std::string& publicId) noexcept
{
  std::optional<boxpp::MysqlConnectionGuard> connection = service.getAuditMysql().acquireConnection();
  if (!connection)
  {
    return boxpp::StorageResult<void>::ofError(boxpp::notConnected(auditDatabase));
  }

  sqlpp::mysql::connection& audit = **connection;
  return boxpp::guardedMysql<void>(auditDatabase,
                                   audit,
                                   [&audit, &publicId]
                                   {
                                     const db::audit::NoteAudit noteAudit{};
                                     audit(sqlpp::insert_into(noteAudit).set(noteAudit.notePublicId = publicId, noteAudit.action = "created"));
                                     return boxpp::StorageResult<void>::of();
                                   });
}

/// Adds one to the counter `key` in the `cache` Redis (INCR) and reads its new value into a
/// CounterData.
boxpp::StorageResult<CounterData> increment(DemoServiceBase& service, const std::string& key) noexcept
{
  return boxpp::guardedRedis<CounterData>(countersDatabase,
                                          [&service, &key]
                                          {
                                            const std::int64_t value                    = service.getCacheRedis().getClient().incr(key);
                                            const boxpp::CreateResult<CounterData> made = CounterDataValidator::create({.value = value});
                                            return made.model ? boxpp::StorageResult<CounterData>::of(*made.model)
                                                              : boxpp::StorageResult<CounterData>::ofError(boxpp::corrupt(key, made.error.value_or("refused")));
                                          });
}

} // namespace

DemoStorage::DemoStorage(DemoServiceBase& service) noexcept
  : service_(service)
  , notes_(
      [&service]
      {
        return service.getNotesPostgres().acquireConnection();
      })
{
}

boxpp::StorageResult<Note> DemoStorage::createNote(const CreateNoteRequest& request) noexcept
{
  const boxpp::StorageResult<Note> stored = storeNote(notes_, request);
  const Note* const note                  = boxpp::valueOf(stored);
  if (!note)
  {
    return stored;
  }

  // The audit trail is another database. The note is stored either way; a failed audit write is
  // logged, not returned.
  const std::string publicId               = note->public_id().value();
  const boxpp::StorageResult<void> audited = auditCreated(service_, publicId);
  if (!audited.ok())
  {
    spdlog::error("[demo] note {} stored, but writing its audit row failed: {}", publicId, boxpp::errorOf(audited).message());
  }

  return stored;
}

boxpp::StorageResult<NoteList> DemoStorage::getNotes() noexcept
{
  return boxpp::onLentConnection<NoteList>(notesDatabase,
                                           notes_,
                                           [](sqlpp::postgresql::connection& connection)
                                           {
                                             const db::notes::Notes notes{};
                                             return noteListFrom(
                                               connection(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.asc())));
                                           });
}

boxpp::StorageResult<NoteList> DemoStorage::getLatestNotes(const std::uint32_t limit) noexcept
{
  return boxpp::onLentConnection<NoteList>(
    notesDatabase,
    notes_,
    [limit](sqlpp::postgresql::connection& connection)
    {
      const db::notes::Notes notes{};
      return noteListFrom(connection(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.desc()).limit(limit)));
    });
}

boxpp::StorageResult<std::optional<Note>> DemoStorage::getNote(const boxpp::Uuid& publicId) noexcept
{
  return boxpp::onLentConnection<std::optional<Note>>(notesDatabase,
                                                      notes_,
                                                      [&publicId](sqlpp::postgresql::connection& connection)
                                                      {
                                                        const db::notes::Notes notes{};
                                                        return boxpp::firstModel<NoteValidator>(
                                                          connection(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.publicId == publicId.value())),
                                                          notesTable);
                                                      });
}

boxpp::StorageResult<CounterData> DemoStorage::countHeartbeat() noexcept
{
  return increment(service_, heartbeatsKey);
}

boxpp::StorageResult<CounterData> DemoStorage::countStoredNote() noexcept
{
  return increment(service_, notesStoredKey);
}

} // namespace demo
