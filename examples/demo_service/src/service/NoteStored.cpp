#include "generated/cpp/models/storage/CounterData.hpp"
#include "service/DemoService.hpp"

#include <boxpp/service/ResultMacros.hpp>
#include <spdlog/spdlog.h>

boxpp::ServiceResult<void> DemoService::noteStored(const NoteStored& event) noexcept
{
  const auto count = OR_503(storage_.countStoredNote());

  spdlog::info("[demo] note #{} stored — {} so far", event.note().id().value(), count.value());
  return boxpp::ServiceResult<void>::of();
}
