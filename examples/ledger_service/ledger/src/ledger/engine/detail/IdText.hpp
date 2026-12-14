#pragma once

// An id as the engine's words show it: its number.

#include "ledger/core/ProtocolTypes.hpp"

#include <string>

namespace ledger
{

std::string idText(const JournalEntryId& id) noexcept;
std::string idText(const AccountId& id) noexcept;

} // namespace ledger
