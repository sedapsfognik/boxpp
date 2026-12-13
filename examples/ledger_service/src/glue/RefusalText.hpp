#pragma once

#include "generated/cpp/models/core/PostingOutcome.hpp"

#include <string>

namespace ledger_service
{

// The words of a posting's refusal, or "" when it wasn't refused.
std::string refusalText(const PostingOutcome& outcome) noexcept;

} // namespace ledger_service
