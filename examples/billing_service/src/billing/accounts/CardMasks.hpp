#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/CardMasks.hpp"
#include "generated/cpp/types/PlayerId.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::accounts
{

/// Today's GET /public/player_card_masks (getPlayerCardMasks, DA:986-1007 → PD:462-500): the player's KYC card
/// masks, the one of their latest approved deposit first.
Outcome<CardMasks> cardMasks(Billing& billing, const billing_api::PlayerId& player) noexcept;

} // namespace billing::accounts
