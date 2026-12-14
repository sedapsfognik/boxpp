#include "ledger/core/PostingWentThrough.hpp"

#include "ledger/core/ProtocolTypes.hpp"

namespace ledger
{

bool postingWentThrough(const PostingOutcome& outcome) noexcept
{
  return outcome.result() == PostingResult::Posted || outcome.result() == PostingResult::AlreadyPosted || outcome.result() == PostingResult::NothingToPost;
}

} // namespace ledger
