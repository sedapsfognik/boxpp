#pragma once

// The demo's business logic: every operation the service can do, one entry point.
//
// The spec generates DemoServiceBase (generated/cpp/service/DemoService/DemoServiceBase.hpp): the
// declared resources and their accessors, the routes. This class derives from it and holds what
// the logic needs as members (here the storage); main() constructs it. A handler (src/<Endpoint>.cpp)
// gets it as its first parameter, `DemoService& service`, calls one method and answers the result
// (`return Result::of(service.getNoteLookup(query->publicId()));`): no storage, no SQL, no logic there.
//
// The methods take and return generated models: a value, or a boxpp::ServiceResult<T> that may carry the
// boxpp::ServiceError saying why there is none. Each is defined in its own file,
// src/service/<Operation>.cpp, named after the method (CreateNote.cpp); DemoService.cpp holds the lifetime.

#include "generated/cpp/models/EchoResponse.hpp"
#include "generated/cpp/models/HealthResponse.hpp"
#include "generated/cpp/models/Note.hpp"
#include "generated/cpp/models/NoteList.hpp"
#include "generated/cpp/models/requests/CreateNoteRequest.hpp"
#include "generated/cpp/models/rmq/Echoed.hpp"
#include "generated/cpp/models/rmq/NoteStored.hpp"
#include "generated/cpp/service/DemoService/DemoServiceBase.hpp"
#include "storage/DemoStorage.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

class DemoService final : public DemoServiceBase
{
public:
  explicit DemoService(const DemoServiceSettingsBase& settings) noexcept;

  // --- Health and echo ---------------------------------------------------------------------------

  // The service is up.
  boxpp::ServiceResult<HealthResponse> getHealth() noexcept;
  // The text back, as an EchoResponse (HTTP and WebSocket).
  boxpp::ServiceResult<EchoResponse> echo(const std::string& text) noexcept;
  // The text back, as the Echoed event (RabbitMQ).
  boxpp::ServiceResult<Echoed> echoEvent(const std::string& text) noexcept;
  // An Echoed event came back: logs it.
  boxpp::ServiceResult<void> echoed(const Echoed& event) noexcept;

  // --- Notes -------------------------------------------------------------------------------------

  // Stores the note (PostgreSQL `notes`, its audit row in MySQL `audit`) and returns it as stored.
  boxpp::ServiceResult<Note> createNote(const CreateNoteRequest& request) noexcept;
  // Stores the note and returns the NoteStored event about it (RabbitMQ).
  boxpp::ServiceResult<NoteStored> storeNote(const CreateNoteRequest& request) noexcept;
  // A NoteStored event came back: counts it (Redis `cache`) and logs the count.
  boxpp::ServiceResult<void> noteStored(const NoteStored& event) noexcept;
  // Every stored note, oldest first.
  boxpp::ServiceResult<NoteList> getNotes() noexcept;
  // The newest `limit` notes, newest first.
  boxpp::ServiceResult<NoteList> getLatestNotes(std::uint32_t limit) noexcept;
  // The note with this public id; NotFound when there is none.
  boxpp::ServiceResult<Note> getNote(const boxpp::Uuid& publicId) noexcept;
  // The note with this public id, or nothing: the HTTP read (`200: json::optional<Note>`), whose caller
  // decides whether a missing note is an error. getNote above is the WebSocket and Telegram reads', which
  // have no null to answer and reply NotFound.
  boxpp::ServiceResult<std::optional<Note>> getNoteLookup(const boxpp::Uuid& publicId) noexcept;

  // --- The chron job -----------------------------------------------------------------------------

  // One more heartbeat: counts it (Redis `cache`) and logs that the service is alive.
  boxpp::ServiceResult<void> heartbeat() noexcept;

  // --- The bots' answers -------------------------------------------------------------------------

  // The note with this public id as a line of text, or why there is none.
  std::string getNoteText(const boxpp::Uuid& publicId) noexcept;
  /// The note as the bot shows it, or why it can't (NoteText.cpp; pure).
  static std::string getNoteTextOf(const boxpp::ServiceResult<Note>& found) noexcept;
  // The newest `limit` notes, one per line, or why there are none.
  std::string getLatestNotesText(std::uint32_t limit) noexcept;
  /// The latest notes as the bot lists them, "No notes yet." for none, or why they can't be read
  /// (LatestNotesText.cpp; pure).
  static std::string getLatestNotesTextOf(const boxpp::ServiceResult<NoteList>& notes) noexcept;

protected:
  bool onInit() noexcept override;
  void onShutdown() noexcept override;

private:
  demo::DemoStorage storage_;
};
