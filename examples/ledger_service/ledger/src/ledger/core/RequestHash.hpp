#pragma once

#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <string>

namespace ledger
{

// Deterministic hash of the caller-controlled part of a journal entry and the service posting it
// (what makes two requests "the same" for idempotency): 16 lowercase hex digits, stored with the
// journal entry. A planner's output is not part of it (it depends on balances), its input is.
std::string requestHash(const JournalEntrySpec& spec, const ServiceName& service) noexcept;

} // namespace ledger
