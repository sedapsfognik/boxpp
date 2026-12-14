#pragma once

#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>
#include <string>

namespace ledger
{

// Words for a model's text field: at most `maxBytes`, cut at a UTF-8 character boundary, never
// dropped; empty words become "-".
std::string cutToBytes(const std::string& words, std::uint64_t maxBytes) noexcept;

// The ledger's words for people, cut to their type: why an operation was refused (Refusal), and a
// storage failure or a reconciliation finding (Message).
Refusal asRefusal(const std::string& why) noexcept;
Message asMessage(const std::string& words) noexcept;

} // namespace ledger
