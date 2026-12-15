#pragma once

#include "billing/app/Billing.hpp"
#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/WithdrawalHints.hpp"
#include "generated/cpp/models/requests/WithdrawalHintsRequest.hpp"
#include "generated/cpp/types/PlayerId.hpp"

namespace billing::withdrawals
{

/// What the player may withdraw and where (today's requestWithdrawalHints, WithdrawalAPI.cpp:2680-2857):
/// the global allowance (an amount above it refused, 0 asking for the most), the mandatory methods covering
/// the amount and, when they don't, every deposit's method for the rest; the methods a limit refuses listed
/// apart with the limit they cross. Read-only here (today a Ludoman hit logs the player out:
/// account_service's limit check). `player` is the path's (the authenticated player).
Outcome<WithdrawalHints> withdrawalHints(const Billing& billing, const billing_api::PlayerId& player, const WithdrawalHintsRequest& request) noexcept;

} // namespace billing::withdrawals
