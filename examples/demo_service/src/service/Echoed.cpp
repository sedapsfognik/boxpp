#include "service/DemoService.hpp"

#include <spdlog/spdlog.h>

boxpp::ServiceResult<void> DemoService::echoed(const Echoed& event) noexcept
{
  spdlog::info("[demo] echoed: '{}'", event.text());
  return boxpp::ServiceResult<void>::of();
}
