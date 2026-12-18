#include "storage/engine/detail/PostingOutcomes.hpp"

#include "PostingOutcomeValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/TextForPeople.hpp"

#include <boxpp/model/CreateResult.hpp>

namespace ledger
{

PostingOutcome getOutcomeOf(const PostingOutcome::Fields& fields) noexcept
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

PostingOutcome getOutcome(const PostingResult result, const std::string& why, const std::optional<JournalEntryId>& journalEntryId) noexcept
{
  return getOutcomeOf({
    .result           = result,
    .journal_entry_id = journalEntryId,
    .error            = why.empty() ? std::nullopt : std::optional<Refusal>(asRefusal(why)),
  });
}

PostingOutcome getStorageOutcome(const boxpp::StorageError& failure) noexcept
{
  return getOutcome(failure.type() == boxpp::StorageErrorType::Retryable ? PostingResult::RetryTransaction : PostingResult::Unavailable, failure.message());
}

} // namespace ledger
