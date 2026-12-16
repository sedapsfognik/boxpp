#pragma once

template<typename T>
boxpp::ServiceResult<T> BillingService::answered(const boxpp::ServiceResult<T>& outcome, const Fold fold) noexcept
{
  if (outcome.failure)
  {
    return boxpp::ServiceResult<T>::fail(fold(*outcome.failure));
  }

  return outcome;
}
