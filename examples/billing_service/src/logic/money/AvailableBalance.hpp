#pragma once

#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/models/PlayerBalances.hpp"
#include "generated/cpp/types/Cents.hpp"

namespace billing::money
{

/// The player's available balance in a money config, from the ledger's answer to getPlayerBalances: the
/// PlayerAvailable account's balance, 0 when the player has no such account yet. What billing reads of the
/// money (docs/DESIGN.md §2); what it books goes to the ledger as at-least-once calls (billing/ledger/LedgerRequests).
billing_api::Cents getAvailableBalance(const PlayerBalances& playerBalances, const MoneyConfig& moneyConfig) noexcept;

} // namespace billing::money
