#pragma once

template<typename T>
boxpp::ServiceResult<T> BillingService::answered(const boxpp::ServiceResult<T>& outcome, const Fold fold) noexcept
{
  if (outcome.error)
  {
    return boxpp::ServiceResult<T>::ofError(fold(*outcome.error));
  }

  return outcome;
}
