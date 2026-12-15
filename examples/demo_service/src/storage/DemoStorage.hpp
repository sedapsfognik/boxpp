#pragma once

// The demo's storage: the one door to every piece of data the service keeps. The notes live in the
// `notes` PostgreSQL database, each stored note is recorded in the `audit` MySQL database, and the
// counters live in the `cache` Redis. The service holds the one storage (DemoService::storage_,
// src/DemoService.hpp) and its business methods call its members; nothing else does, and nothing
// sees SQL, a table, a Redis key or a connection. It is built with the service, before start()
// creates the resources: it keeps the generated base, whose accessors it calls per member
// (notesPostgres(), auditMysql(), cacheRedis()), each taking a connection for that call only.
//
// Models in, models out: every member takes and returns generated models from the spec
// (protocol/spec/models), read straight from the row or value by the model's validator, so what
// comes out has been validated. A stored value its model refuses is an error, like a database
// that can't be reached.
//
// Nothing here throws: sqlpp11 and redis++ throw, and DemoStorage.cpp catches them around each
// member's own calls (`try // nothrow: …`); what they threw comes back as the result's error.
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

#include <boxpp/model/CreateResult.hpp>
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
  boxpp::CreateResult<Note> createNote(const CreateNoteRequest& request) noexcept;
  // Every stored note, oldest first.
  boxpp::CreateResult<NoteList> listNotes() noexcept;
  // The newest `limit` notes, newest first.
  boxpp::CreateResult<NoteList> latestNotes(std::uint32_t limit) noexcept;
  // The note with this public id; nullopt when there is none.
  std::optional<boxpp::CreateResult<Note>> findNote(const boxpp::Uuid& publicId) noexcept;

  // --- Counters (Redis `cache`) ------------------------------------------------------------------

  // One more heartbeat of the chron job: the count so far.
  boxpp::CreateResult<CounterData> countHeartbeat() noexcept;
  // One more stored note (a NoteStored event): the count so far.
  boxpp::CreateResult<CounterData> countStoredNote() noexcept;

private:
  DemoServiceBase& service_;
};

} // namespace demo
