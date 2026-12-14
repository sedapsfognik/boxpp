#include "billing/catalog/GlobalLimitList.hpp"

#include "billing/core/ExpectValid.hpp"
#include "generated/cpp/models/GlobalLimitValidator.hpp"
#include "generated/cpp/models/GlobalLimitsValidator.hpp"

#include <optional>
#include <vector>

#include <initializer_list>

namespace billing::catalog
{

namespace
{

std::vector<GlobalLimit> limitsOf(const GlobalLimitSettings& limits) noexcept
{
  std::vector<GlobalLimit> listed;
  for (const std::optional<billing_api::CentsOrZero>& limit : {limits.daily(), limits.weekly(), limits.monthly()})
  {
    if (limit)
    {
      listed.push_back(expectValid(GlobalLimitValidator::create(GlobalLimit::Fields{.limit = *limit}), "GlobalLimit"));
    }
  }
  return listed;
}

} // namespace

GlobalLimits globalLimits(const BillingSettings& settings) noexcept
{
  return expectValid(GlobalLimitsValidator::create(GlobalLimits::Fields{
                       .global_withdrawal_limits = limitsOf(settings.global_withdrawal_limits()),
                       .global_deposit_limits    = limitsOf(settings.global_deposit_limits()),
                     }),
                     "GlobalLimits");
}

} // namespace billing::catalog
