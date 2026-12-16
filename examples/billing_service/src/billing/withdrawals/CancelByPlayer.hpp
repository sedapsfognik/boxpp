#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/models/requests/WithdrawalCancelByPlayer.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <optional>

class BillingService;

namespace billing::withdrawals
{

/// The player cancels a withdrawal still waiting for approval (today's cancelWithdrawalByPlayer,
/// WithdrawalAPI.cpp:2438-2500): the player's latest withdrawal row of the uuid must be the request
/// itself; then cancelWithdrawal (WithdrawalCancelledByPlayer, WithdrawalCancelByPlayer) and the ledger
/// posting delivered. `player` is the path's (the authenticated player).
std::optional<boxpp::ServiceError>
cancelWithdrawalByPlayer(const BillingService& billing, const billing_api::PlayerId& player, const WithdrawalCancelByPlayer& request) noexcept;

} // namespace billing::withdrawals
