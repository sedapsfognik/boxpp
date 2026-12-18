#include "generated/cpp/models/BillingHealthValidator.hpp"
#include "service/BillingService.hpp"

#include <string>

boxpp::ServiceResult<BillingHealth> BillingService::getHealth() noexcept
{
  return boxpp::ServiceResult<BillingHealth>::of(BillingHealthValidator::create(std::string("ok")));
}
