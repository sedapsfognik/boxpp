#include "logic/catalog/GlobalLimitList.hpp"

#include "generated/cpp/models/GlobalLimitValidator.hpp"
#include "generated/cpp/models/GlobalLimitsValidator.hpp"
#include "logic/core/ExpectValid.hpp"

#include <optional>
#include <vector>

#include <initializer_list>

namespace billing::catalog
{

namespace
{

std::vector<GlobalLimit> getLimits(const GlobalLimitSettings& limits) noexcept
{
  std::vector<GlobalLimit> listed;
  for (const std::optional<billing_api::CentsOrZero>& limit : {limits.daily(), limits.weekly(), limits.monthly()})
  {
    if (limit)
    {
      listed.push_back(expectValid(GlobalLimitValidator::create({.limit = *limit}), "GlobalLimit"));
    }
  }

  return listed;
}

} // namespace

GlobalLimits getGlobalLimits(const BillingSettings& settings) noexcept
{
  return expectValid(GlobalLimitsValidator::create({
                       .globalWithdrawalLimits = getLimits(settings.globalWithdrawalLimits()),
                       .globalDepositLimits    = getLimits(settings.globalDepositLimits()),
                     }),
                     "GlobalLimits");
}

} // namespace billing::catalog
