#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/types/IpAddress.hpp"

#include <optional>

namespace billing::withdrawals
{

/// An approval needs the approver's IP (X-Real-Ip, forwarded as the body's customer_ip) unless the
/// settings waive it (today: ip_data.api_key is the INVALID_IP_DATA_API_KEY placeholder; here
/// require_real_ip). 400 "X-Real-Ip is empty" without it.
std::optional<BillingFailure> checkRealIp(const BillingSettings& settings, const std::optional<billing_api::IpAddress>& customerIp) noexcept;

} // namespace billing::withdrawals
