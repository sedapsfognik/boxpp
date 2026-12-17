#include "logic/core/PostingWentThrough.hpp"

#include "logic/core/ProtocolTypes.hpp"

namespace ledger
{

bool postingWentThrough(const PostingOutcome& outcome) noexcept
{
  return outcome.result() == PostingResult::Posted || outcome.result() == PostingResult::AlreadyPosted || outcome.result() == PostingResult::NothingToPost;
}

} // namespace ledger
