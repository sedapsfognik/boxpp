#include "generated/cpp/service/DemoService/DemoService.hpp"
#include "src/storage/NotesStorage.hpp"

#include <spdlog/spdlog.h>

// DemoService lifecycle hooks.
//
// The base service (boxpp::BaseService) creates, wires and runs every
// configured subsystem — HTTP (with auth), WebSocket, RabbitMQ, Redis, MySQL,
// PostgreSQL, the Telegram bot and the chron scheduler — registering each one's
// routes and starting it only when its settings section is present. Implement
// only service-specific logic here: onInit() runs once LAST, after every
// configured subsystem is up, so it may use any of them; onShutdown() runs once
// FIRST on shutdown, while every subsystem is still alive.

bool DemoService::onInit()
{
  // The notes endpoints need their table. A real service would run migrations
  // instead; the demo creates the table if it is missing.
  if (!demo::storage::hasNotesDatabase(*this))
  {
    spdlog::info("[demo] no 'postgres' or 'db' settings — the /private/notes endpoints answer 503");
    return true;
  }

  if (auto err = demo::storage::ensureNotesTable(*this))
  {
    spdlog::error("[demo] {}", *err);
    return false;
  }
  spdlog::info("[demo] notes are stored in {}", demo::storage::notesDatabaseName(*this));
  return true;
}

void DemoService::onShutdown()
{
}
