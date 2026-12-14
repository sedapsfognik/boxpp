#include "src/glue/RmqAnswers.hpp"

#include "generated/cpp/enums/PostingResult.hpp"
#include "generated/cpp/enums/PostingResultConversions.hpp"
#include "generated/cpp/models/rmq/EntryPostedValidator.hpp"
#include "generated/cpp/types/IdempotencyKey.hpp"
#include "src/glue/RefusalText.hpp"

#include <optional>

#include <spdlog/spdlog.h>

namespace ledger_service
{

boxpp::RmqResult<EntryPosted> rmqAnswerOf(const PostingOutcome& outcome, const std::string& idempotencyKey) noexcept
{
  const std::string why = ledger_api::toStringStd(outcome.result()) + ": " + refusalText(outcome);
  switch (outcome.result())
  {
    case ledger_api::PostingResult::Posted:
    case ledger_api::PostingResult::AlreadyPosted:
    {
      const std::optional<ledger_api::IdempotencyKey> key = ledger_api::IdempotencyKey::create(idempotencyKey).value;
      if (!key)
      {
        return boxpp::RmqResult<EntryPosted>::makeError("idempotency key refused: " + why);
      }
      return boxpp::RmqResult<EntryPosted>(EntryPostedValidator::create({
                                                                          .journal_entry_id = outcome.journal_entry_id(),
                                                                          .result           = outcome.result(),
                                                                          .idempotency_key  = *key,
                                                                        })
                                             .model);
    }
    case ledger_api::PostingResult::Unavailable:
    case ledger_api::PostingResult::RetryTransaction:
      return boxpp::RmqResult<EntryPosted>::makeRetry(why);
    default:
      spdlog::error("[ledger] payment event {} refused: {}", idempotencyKey, why);
      return boxpp::RmqResult<EntryPosted>::makeError(why);
  }
}

} // namespace ledger_service
