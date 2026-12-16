#include "billing/core/ServiceErrors.hpp"

#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"

namespace billing
{

boxpp::ServiceError badRequest(const billing_api::DepositErrorCode code, const std::string& message) noexcept
{
  return boxpp::badRequest(message, billing_api::toStringStd(code));
}

boxpp::ServiceError badRequest(const billing_api::WithdrawalErrorCode code, const std::string& message) noexcept
{
  return boxpp::badRequest(message, billing_api::toStringStd(code));
}

boxpp::ServiceError internal(const billing_api::DepositErrorCode code, const std::string& message) noexcept
{
  return boxpp::internal(message, billing_api::toStringStd(code));
}

boxpp::ServiceError internal(const billing_api::WithdrawalErrorCode code, const std::string& message) noexcept
{
  return boxpp::internal(message, billing_api::toStringStd(code));
}

} // namespace billing
