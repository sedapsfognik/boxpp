#include "psps/payplace/PayplacePreauth.hpp"

#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <optional>

// The chron job of Payplace's card holds: a failure is the job's error, logged; the job stays scheduled.

boxpp::ServiceResult<void> BillingService::payplacePreauth() noexcept
{
  const std::optional<boxpp::ServiceError> failed = billing::psps::payplace::runPreauth(*this);
  return failed ? boxpp::ServiceResult<void>::ofError(*failed) : boxpp::ServiceResult<void>::of();
}
