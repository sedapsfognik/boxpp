#include "service/DemoService.hpp"

#include "generated/cpp/models/storage/CounterData.hpp"

#include <utility>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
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

boxpp::ServiceResult<void> DemoService::heartbeat() noexcept
{
  const boxpp::StorageResult<CounterData> counted = storage_.countHeartbeat();
  const CounterData* const count                  = boxpp::valueOf(counted);
  if (!count)
  {
    return boxpp::ServiceResult<void>::ofError(boxpp::asServiceError(boxpp::errorOf(counted)));
  }

  spdlog::info("[demo] heartbeat #{} — service '{}' is alive", count->value(), getServiceName());
  return boxpp::ServiceResult<void>::of();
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
