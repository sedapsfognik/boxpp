#pragma once

#include "PostingOutcome.hpp"

namespace ledger
{

// Whether the posting went through (Posted, AlreadyPosted, NothingToPost).
bool postingWentThrough(const PostingOutcome& outcome) noexcept;

} // namespace ledger
