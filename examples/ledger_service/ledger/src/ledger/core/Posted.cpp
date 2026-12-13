#include "ledger/core/Posted.hpp"

#include "ledger/core/ProtocolTypes.hpp"

namespace ledger
{

bool posted(const PostingOutcome& outcome) noexcept
{
  return outcome.result() == PostingResult::Posted || outcome.result() == PostingResult::AlreadyPosted || outcome.result() == PostingResult::NothingToPost;
}

} // namespace ledger
