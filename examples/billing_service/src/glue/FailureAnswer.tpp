#pragma once

#include "generated/cpp/enums/FailureKind.hpp"

namespace billing_service
{

template<typename Result>
Result answerFailure(const Failure& failure) noexcept
{
  switch (failure.kind())
  {
    case billing_api::FailureKind::BadRequest:
    case billing_api::FailureKind::NotFound:
    case billing_api::FailureKind::ProviderFailed:
      return Result::badRequest(failure.description(), failure.code());
    case billing_api::FailureKind::Unavailable:
    case billing_api::FailureKind::Internal:
      return Result::serviceUnavailable(failure.description(), failure.code());
  }
  return Result::serviceUnavailable(failure.description(), failure.code());
}

template<typename Result>
Result answerUnavailable(const Failure& failure) noexcept
{
  return Result::serviceUnavailable(failure.description(), failure.code());
}

} // namespace billing_service
