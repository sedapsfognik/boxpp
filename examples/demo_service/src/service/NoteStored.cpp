#include "generated/cpp/models/storage/CounterData.hpp"
#include "service/DemoService.hpp"

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <spdlog/spdlog.h>

boxpp::ServiceResult<void> DemoService::noteStored(const NoteStored& event) noexcept
{
  const boxpp::StorageResult<CounterData> counted = storage_.countStoredNote();
  const CounterData* const count                  = boxpp::valueOf(counted);
  if (!count)
  {
    return boxpp::ServiceResult<void>::ofError(boxpp::asServiceError(boxpp::errorOf(counted)));
  }

  spdlog::info("[demo] note #{} stored — {} so far", event.note().id().value(), count->value());
  return boxpp::ServiceResult<void>::of();
}
