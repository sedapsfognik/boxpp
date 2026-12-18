#pragma once

#include "generated/cpp/models/GlobalLimits.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

namespace billing::catalog
{

/// Today's GET /public/limits/global_withdrawal_deposit_limits (DA:731-767): the configured global limits,
/// daily, weekly, monthly, amounts only. TODO(billing): today all three are required settings (SET:355-363); here a
/// window without one is left out of its list.
GlobalLimits getGlobalLimits(const BillingSettings& settings) noexcept;

} // namespace billing::catalog
