#pragma once

#include <string>

namespace billing::providers::insideex
{

/// A payout's pocket_address (the player's card-number field) as billing stores it: the first six and last
/// four characters joined by `+` (CardMask's form); a text too short to hide anything is all `*`. The full
/// value is sent to InsideEx, never stored. TODO(billing): Internal has the same function
/// (InternalPayoutRequest's maskedCard); one shared copy is asked for in docs/requests/insideex-payplay.md.
std::string maskedPocketAddress(const std::string& pocketAddress) noexcept;

} // namespace billing::providers::insideex
