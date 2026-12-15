#pragma once

#include "generated/cpp/enums/BillingFailureKind.hpp"

namespace billing_service
{

template<typename Result>
Result answerFailure(const BillingFailure& failure) noexcept
{
  switch (failure.kind())
  {
    case billing_api::BillingFailureKind::BadRequest:
    case billing_api::BillingFailureKind::NotFound:
    case billing_api::BillingFailureKind::ProviderFailed:
      return Result::badRequest(failure.description(), failure.code());
    case billing_api::BillingFailureKind::Unavailable:
    case billing_api::BillingFailureKind::Internal:
      return Result::serviceUnavailable(failure.description(), failure.code());
  }
  return Result::serviceUnavailable(failure.description(), failure.code());
}

template<typename Result>
Result answerUnavailable(const BillingFailure& failure) noexcept
{
  return Result::serviceUnavailable(failure.description(), failure.code());
}

} // namespace billing_service
