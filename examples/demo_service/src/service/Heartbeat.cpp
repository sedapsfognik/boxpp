#include "generated/cpp/models/storage/CounterData.hpp"
#include "service/DemoService.hpp"

#include <boxpp/service/ResultMacros.hpp>
#include <spdlog/spdlog.h>

boxpp::ServiceResult<void> DemoService::heartbeat() noexcept
{
  const auto count = OR_503(storage_.countHeartbeat());

  spdlog::info("[demo] heartbeat #{} — service '{}' is alive", count.value(), getServiceName());
  return boxpp::ServiceResult<void>::of();
}
