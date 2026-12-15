#include "billing/core/Failures.hpp"

#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"

namespace billing
{

boxpp::Failure badRequest(const billing_api::DepositErrorCode code, const std::string& message) noexcept
{
  return boxpp::badRequest(message, billing_api::toStringStd(code));
}

boxpp::Failure badRequest(const billing_api::WithdrawalErrorCode code, const std::string& message) noexcept
{
  return boxpp::badRequest(message, billing_api::toStringStd(code));
}

boxpp::Failure internal(const billing_api::DepositErrorCode code, const std::string& message) noexcept
{
  return boxpp::internal(message, billing_api::toStringStd(code));
}

boxpp::Failure internal(const billing_api::WithdrawalErrorCode code, const std::string& message) noexcept
{
  return boxpp::internal(message, billing_api::toStringStd(code));
}

} // namespace billing
