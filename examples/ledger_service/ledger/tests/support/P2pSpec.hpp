#pragma once

#include "ledger/core/Amount.hpp"
#include "ledger/core/JournalEntrySpec.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace ledger::test
{

// A hand-made journal entry (the engine's tests post what no template would): `amount` from player
// `from`'s available to `to`'s as a P2pTransferred, keyed `key` when there is one.
JournalEntrySpec p2pSpec(std::uint64_t from, std::uint64_t to, Amount amount, const std::optional<std::string>& key = std::nullopt) noexcept;

} // namespace ledger::test
