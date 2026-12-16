#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/account/BillingPlayerProfile.hpp"
#include "generated/cpp/models/account/LimitCheckAnswer.hpp"
#include "generated/cpp/models/core/DepositLimitVerdict.hpp"
#include "generated/cpp/models/requests/DepositRequest.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

#include <chrono>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::deposits
{

/// Today's checkLimits for a deposit request (BC:2708-2775), inside the deposit's transaction: the traffic
/// minimum from the player's profile, the provider's bounds from its hints row, account_service's answer and the
/// global limits over the player's deposit rows; the verdict that decides (DepositLimits).
boxpp::ServiceResult<DepositLimitVerdict> checkDepositLimits(BillingTx& tx,
                                                             const BillingSettings& settings,
                                                             const billing_api::PlayerId& player,
                                                             const DepositRequest& request,
                                                             const BillingPlayerProfile& profile,
                                                             const LimitCheckAnswer& account,
                                                             std::chrono::system_clock::time_point now) noexcept;

} // namespace billing::deposits
