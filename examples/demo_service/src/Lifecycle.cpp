#include "generated/cpp/service/DemoService/DemoService.hpp"

#include <spdlog/spdlog.h>

// DemoService lifecycle hooks.
//
// The base service (boxpp::BaseService) creates, wires and runs every resource
// the spec declares (`resources:` in DemoService.yaml) — two HTTP servers, the
// `notes` PostgreSQL and `audit` MySQL databases, the `cache` Redis, the `bus`
// RabbitMQ connection, the `public` WebSocket server, the `main` Telegram bot —
// plus the chron scheduler, and refuses to start when the settings miss one.
// Implement only service-specific logic here: onInit() runs once LAST, after
// every resource is up, so it may use any of them; onShutdown() runs once FIRST
// on shutdown, while every resource is still alive.

bool DemoService::onInit() noexcept
{
  // Nothing to prepare: the tables exist before the service starts — the
  // databases' migrations (db/<resource>/migrations) create them.
  spdlog::info("[demo] notes are stored in postgres 'notes', their audit trail in mysql 'audit'");
  return true;
}

void DemoService::onShutdown() noexcept
{
}
