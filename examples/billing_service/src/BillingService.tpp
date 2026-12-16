#pragma once

template<typename T>
boxpp::Outcome<T> BillingService::answered(const boxpp::Outcome<T>& outcome, const Fold fold) noexcept
{
  if (outcome.failure)
  {
    return boxpp::Outcome<T>::fail(fold(*outcome.failure));
  }

  return outcome;
}
