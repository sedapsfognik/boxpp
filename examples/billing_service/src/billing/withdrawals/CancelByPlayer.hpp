#pragma once

#include "billing/app/Billing.hpp"
#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/requests/WithdrawalCancelByPlayer.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <optional>

namespace billing::withdrawals
{

/// The player cancels a withdrawal still waiting for approval (today's cancelWithdrawalByPlayer,
/// WithdrawalAPI.cpp:2438-2500): the player's latest withdrawal row of the uuid must be the request
/// itself; then cancelWithdrawal (WithdrawalCancelledByPlayer, WithdrawalCancelByPlayer) and the ledger
/// posting delivered. `player` is the path's (the authenticated player).
std::optional<BillingFailure>
cancelWithdrawalByPlayer(const Billing& billing, const billing_api::PlayerId& player, const WithdrawalCancelByPlayer& request) noexcept;

} // namespace billing::withdrawals
