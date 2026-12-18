#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "service/LedgerService.hpp"

boxpp::ServiceResult<HealthResponse> LedgerService::getHealth() noexcept
{
  return boxpp::ServiceResult<HealthResponse>::of(HealthResponseValidator::create()); // status is the spec's const: always "ok"
}
