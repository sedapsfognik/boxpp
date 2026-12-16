#include "DemoService.hpp"

#include "generated/cpp/models/storage/CounterData.hpp"

#include <utility>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/Failures.hpp>
#include <spdlog/spdlog.h>

// The service's lifetime and its chron job.
//
// The base (DemoServiceBase, over boxpp::BaseService) creates, wires and runs every resource the
// spec declares (`resources:` in DemoService.yaml) — two HTTP servers, the `notes` PostgreSQL and
// `audit` MySQL databases, the `cache` Redis, the `bus` RabbitMQ connection, the WebSocket
// servers, the Telegram bots — plus the chron scheduler, and refuses to start when the settings
// miss one. onInit() runs once every resource is connected and before anything is served, so it may
// use any of them; onShutdown() runs once FIRST on shutdown, while every resource is still alive.

DemoService::DemoService(const DemoServiceSettingsBase& settings) noexcept : DemoServiceBase(settings), storage_(*this)
{
}

boxpp::Outcome<void> DemoService::heartbeat() noexcept
{
  const boxpp::CreateResult<CounterData> count = storage_.countHeartbeat();
  if (!count.model)
  {
    return boxpp::Outcome<void>::fail(boxpp::internal(count.error.value_or("redis error")));
  }

  spdlog::info("[demo] heartbeat #{} — service '{}' is alive", count.model->value(), getServiceName());
  return boxpp::Outcome<void>::of();
}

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
