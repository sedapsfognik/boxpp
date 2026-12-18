#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "service/DemoService.hpp"

#include <string>

boxpp::ServiceResult<HealthResponse> DemoService::getHealth() noexcept
{
  return boxpp::ServiceResult<HealthResponse>::of(HealthResponseValidator::create(std::string{"OK"}));
}
