#include "billing/core/Failures.hpp"

#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/core/BillingFailureValidator.hpp"

#include <optional>

#include <boxpp/Fatal.hpp>

namespace billing
{

namespace
{

BillingFailure failureOf(billing_api::BillingFailureKind kind, const std::optional<std::string>& code, const std::string& description) noexcept
{
  const BillingFailure::Fields fields{
    .kind        = kind,
    .code        = code,
    .description = description,
  };
  const boxpp::CreateResult<BillingFailure> made = BillingFailureValidator::create(fields);
  if (!made.model)
  {
    boxpp::fatal("a BillingFailure refused its fields: " + made.error.value_or(""));
  }
  return *made.model;
}

} // namespace

BillingFailure badRequest(billing_api::DepositErrorCode code, const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::BadRequest, billing_api::toStringStd(code), description);
}

BillingFailure badRequest(billing_api::WithdrawalErrorCode code, const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::BadRequest, billing_api::toStringStd(code), description);
}

BillingFailure badRequest(const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::BadRequest, std::nullopt, description);
}

BillingFailure notFound(const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::NotFound, std::nullopt, description);
}

BillingFailure unavailable(const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::Unavailable, std::nullopt, description);
}

BillingFailure providerFailed(const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::ProviderFailed, std::nullopt, description);
}

BillingFailure internal(billing_api::DepositErrorCode code, const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::Internal, billing_api::toStringStd(code), description);
}

BillingFailure internal(billing_api::WithdrawalErrorCode code, const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::Internal, billing_api::toStringStd(code), description);
}

BillingFailure internal(const std::string& description) noexcept
{
  return failureOf(billing_api::BillingFailureKind::Internal, std::nullopt, description);
}

} // namespace billing
