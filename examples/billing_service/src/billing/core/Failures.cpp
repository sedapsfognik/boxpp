#include "billing/core/Failures.hpp"

#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/core/FailureValidator.hpp"

#include <optional>

#include <boxpp/Fatal.hpp>

namespace billing
{

namespace
{

Failure failureOf(billing_api::FailureKind kind, const std::optional<std::string>& code, const std::string& description) noexcept
{
  const Failure::Fields fields{
    .kind        = kind,
    .code        = code,
    .description = description,
  };
  const boxpp::CreateResult<Failure> made = FailureValidator::create(fields);
  if (!made.model)
  {
    boxpp::fatal("a Failure refused its fields: " + made.error.value_or(""));
  }
  return *made.model;
}

} // namespace

Failure badRequest(billing_api::DepositErrorCode code, const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::BadRequest, billing_api::toStringStd(code), description);
}

Failure badRequest(billing_api::WithdrawalErrorCode code, const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::BadRequest, billing_api::toStringStd(code), description);
}

Failure badRequest(const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::BadRequest, std::nullopt, description);
}

Failure notFound(const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::NotFound, std::nullopt, description);
}

Failure unavailable(const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::Unavailable, std::nullopt, description);
}

Failure providerFailed(const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::ProviderFailed, std::nullopt, description);
}

Failure internal(billing_api::DepositErrorCode code, const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::Internal, billing_api::toStringStd(code), description);
}

Failure internal(billing_api::WithdrawalErrorCode code, const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::Internal, billing_api::toStringStd(code), description);
}

Failure internal(const std::string& description) noexcept
{
  return failureOf(billing_api::FailureKind::Internal, std::nullopt, description);
}

} // namespace billing
