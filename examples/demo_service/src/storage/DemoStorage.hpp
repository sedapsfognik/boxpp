#pragma once

// The demo's storage: the one door to every piece of data the service keeps. The notes live in the
// `notes` PostgreSQL database, each stored note is recorded in the `audit` MySQL database, and the
// counters live in the `cache` Redis. The service holds the one storage (DemoService::storage_,
// src/service/DemoService.hpp) and its business methods call its members; nothing else does, and nothing
// sees SQL, a table, a Redis key or a connection. It is built with the service, before start()
// creates the resources: it keeps the generated base, whose accessors it calls per member
// (getNotesPostgres(), getAuditMysql(), getCacheRedis()), each taking a connection for that call only.
//
// Models in, models out: every member takes and returns generated models from the spec
// (protocol/spec/models), read straight from the row or value by the model's validator, so what
// comes out has been validated. A stored value its model refuses is an error, like a database
// that can't be reached.
//
// Nothing here throws, and every member answers a boxpp::StorageResult: PostgreSQL runs on a connection
// boxpp lends (onLentConnection, inside guardedPostgres: boxpp's one catch of sqlpp11), the rows read
// with boxpp's generic readers (PostgresRows.hpp); MySQL runs inside guardedMysql and Redis inside
// guardedRedis, which turn what their drivers throw into a StorageError the same way.
//
// Written by AI and performance-tested, like every boxpp storage (.claude/rules/service-runtime.md,
// "Storage"). The tables come from the migrations in db/<resource>/migrations; their sqlpp11
// classes are generated from the committed snapshots (db/<resource>/schema.sql) at build time.

#include "generated/cpp/models/Note.hpp"
#include "generated/cpp/models/NoteList.hpp"
#include "generated/cpp/models/requests/CreateNoteRequest.hpp"
#include "generated/cpp/models/storage/CounterData.hpp"
#include "generated/cpp/service/DemoService/DemoServiceBase.hpp"

#include <cstdint>
#include <optional>

#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>
#include <boxpp/types/Uuid.hpp>

namespace demo
{

class DemoStorage
{
public:
  explicit DemoStorage(DemoServiceBase& service) noexcept;

  // --- Notes (PostgreSQL `notes`, MySQL `audit`) -------------------------------------------------

  // Stores the note with a new public id, records it in the audit table and returns it as stored:
  // with its row id and the database's created_at. A failed audit write is logged, not returned:
  // the note is stored either way.
  boxpp::StorageResult<Note> createNote(const CreateNoteRequest& request) noexcept;
  // Every stored note, oldest first.
  boxpp::StorageResult<NoteList> getNotes() noexcept;
  // The newest `limit` notes, newest first.
  boxpp::StorageResult<NoteList> getLatestNotes(std::uint32_t limit) noexcept;
  // The note with this public id; nullopt when there is none.
  boxpp::StorageResult<std::optional<Note>> getNote(const boxpp::Uuid& publicId) noexcept;

  // --- Counters (Redis `cache`) ------------------------------------------------------------------

  // One more heartbeat of the chron job: the count so far.
  boxpp::StorageResult<CounterData> countHeartbeat() noexcept;
  // One more stored note (a NoteStored event): the count so far.
  boxpp::StorageResult<CounterData> countStoredNote() noexcept;

private:
  DemoServiceBase& service_;
  const boxpp::PostgresConnectionGuard::Lender notes_; // the `notes` database's connections
};

} // namespace demo
