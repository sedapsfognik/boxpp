#include "ledger/engine/detail/PostingOutcomes.hpp"

#include "PostingOutcomeValidator.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/TextForPeople.hpp"

#include <boxpp/model/CreateResult.hpp>

namespace ledger
{

PostingOutcome outcomeOf(const PostingOutcome::Fields& fields) noexcept
{
  const boxpp::CreateResult<PostingOutcome> built = PostingOutcomeValidator::create(fields);
  if (built.model)
  {
    return *built.model;
  }

  return expectValid(PostingOutcomeValidator::create({
                       .result = PostingResult::Invalid,
                       .error  = asRefusal("the posting's outcome breaks its model: " + built.error.value_or("invalid")),
                     }),
                     "a refused posting");
}

PostingOutcome outcome(const PostingResult result, const std::string& why, const std::optional<JournalEntryId>& journalEntryId) noexcept
{
  return outcomeOf({
    .result           = result,
    .journal_entry_id = journalEntryId,
    .error            = why.empty() ? std::nullopt : std::optional<Refusal>(asRefusal(why)),
  });
}

PostingOutcome storageOutcome(const boxpp::StorageFailure& failure) noexcept
{
  return outcome(failure.fault() == boxpp::StorageFault::Retryable ? PostingResult::RetryTransaction : PostingResult::Unavailable, failure.message().value());
}

} // namespace ledger
