#pragma once

#include "generated/cpp/models/CardMasks.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::accounts
{

/// Today's GET /public/player_card_masks (getPlayerCardMasks, DA:986-1007 → PD:462-500): the player's KYC card
/// masks, the one of their latest approved deposit first.
boxpp::ServiceResult<CardMasks> cardMasks(BillingService& billing, const billing_api::PlayerId& player) noexcept;

} // namespace billing::accounts
