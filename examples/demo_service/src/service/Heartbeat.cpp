#include "generated/cpp/models/storage/CounterData.hpp"
#include "service/DemoService.hpp"

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <spdlog/spdlog.h>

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
