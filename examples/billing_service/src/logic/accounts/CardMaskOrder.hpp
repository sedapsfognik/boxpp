#pragma once

#include "generated/cpp/types/CardMask.hpp"

#include <optional>
#include <string>
#include <vector>

namespace billing::accounts
{

/// A player's verified card masks with the card of their latest approved deposit first (today's
/// PlayerData::getCardMasks, PD:462-500): the mask "<bin>+<last-four-digits>" of that deposit's stored provider
/// answer, if one of the masks is it, then the others in their order. TODO(billing): review — changed from today:
/// an answer that is JSON but not an object threw in today's value() (a 500); here it puts no mask first.
std::vector<billing_api::CardMask> getOrderedCardMasks(const std::vector<billing_api::CardMask>& masks,
                                                       const std::optional<std::string>& latestDepositResponse) noexcept;

} // namespace billing::accounts
