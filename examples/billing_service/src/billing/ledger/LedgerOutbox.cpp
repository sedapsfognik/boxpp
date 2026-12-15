#include "billing/ledger/LedgerOutbox.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/LedgerCallConversions.hpp"
#include "generated/cpp/enums/PostingVerdictConversions.hpp"
#include "generated/cpp/models/core/PostingAnswerValidator.hpp"

#include <string>
#include <vector>

#include <spdlog/spdlog.h>

namespace billing::ledger
{

namespace
{

billing_api::OutboxStatus statusOf(billing_api::PostingVerdict verdict) noexcept
{
  return verdict == billing_api::PostingVerdict::Posted    ? billing_api::OutboxStatus::Posted
         : verdict == billing_api::PostingVerdict::Refused ? billing_api::OutboxStatus::Refused
                                                           : billing_api::OutboxStatus::Pending;
}

PostingAnswer unavailableAnswer(const std::string& why) noexcept
{
  return expectValid(PostingAnswerValidator::create(PostingAnswer::Fields{
                       .verdict = billing_api::PostingVerdict::Unavailable,
                       .result  = std::nullopt,
                       .error   = why,
                     }),
                     "PostingAnswer");
}

// Posts a locked row and records the answer, inside the caller's transaction.
PostingAnswer postLocked(BillingTx& tx, const LedgerPort& ledger, const LedgerPostingData& posting) noexcept
{
  const PostingAnswer answer = ledger.post(posting);
  if (answer.verdict() == billing_api::PostingVerdict::Refused)
  {
    spdlog::error(
      "[billing] the ledger refused {} of {}: {}", billing_api::toStringStd(posting.call()), posting.transaction_uuid().value(), answer.error().value_or(""));
  }
  const std::optional<boxpp::Failure> marked = tx.markLedgerPosting(posting.id(), statusOf(answer.verdict()), answer.error());
  if (marked)
  {
    spdlog::error("[billing] can't record the ledger's answer to posting {}: {}", posting.id().value(), marked->message());
  }
  return answer;
}

} // namespace

PostingAnswer deliver(const BillingStorage& storage, const LedgerPort& ledger, const billing_api::OutboxRowId& id) noexcept
{
  const boxpp::Outcome<PostingAnswer> delivered = storage.write<PostingAnswer>(
    [&ledger, &id](BillingTx& tx) -> boxpp::Outcome<PostingAnswer>
    {
      const boxpp::Outcome<std::optional<LedgerPostingData>> posting = tx.ledgerPostingLocked(id);
      if (!posting.ok())
      {
        return boxpp::Outcome<PostingAnswer>::fail(*posting.failure);
      }
      if (!*posting.value || (*posting.value)->status() != billing_api::OutboxStatus::Pending)
      {
        // Delivered by another worker meanwhile.
        return boxpp::Outcome<PostingAnswer>::of(expectValid(PostingAnswerValidator::create(PostingAnswer::Fields{
                                                               .verdict = billing_api::PostingVerdict::Posted,
                                                               .result  = std::nullopt,
                                                               .error   = std::nullopt,
                                                             }),
                                                             "PostingAnswer"));
      }
      return boxpp::Outcome<PostingAnswer>::of(postLocked(tx, ledger, **posting.value));
    });
  if (!delivered.ok())
  {
    return unavailableAnswer(delivered.failure->message());
  }
  return *delivered.value;
}

PostingAnswer deliverFor(const BillingStorage& storage, const LedgerPort& ledger, const boxpp::Uuid& transactionUuid) noexcept
{
  const boxpp::Outcome<std::vector<billing_api::OutboxRowId>> ids = storage.pendingLedgerPostingIds(transactionUuid);
  if (!ids.ok())
  {
    return unavailableAnswer(ids.failure->message());
  }
  for (const billing_api::OutboxRowId& id : *ids.value)
  {
    const PostingAnswer answer = deliver(storage, ledger, id);
    if (answer.verdict() != billing_api::PostingVerdict::Posted)
    {
      return answer;
    }
  }
  return expectValid(PostingAnswerValidator::create(PostingAnswer::Fields{
                       .verdict = billing_api::PostingVerdict::Posted,
                       .result  = std::nullopt,
                       .error   = std::nullopt,
                     }),
                     "PostingAnswer");
}

boxpp::Outcome<std::uint32_t>
deliverPending(const BillingStorage& storage, const LedgerPort& ledger, std::uint32_t limit, const RefusalHandler& onRefused) noexcept
{
  return storage.write<std::uint32_t>(
    [&ledger, limit, &onRefused](BillingTx& tx) -> boxpp::Outcome<std::uint32_t>
    {
      const boxpp::Outcome<std::vector<LedgerPostingData>> pending = tx.pendingLedgerPostings(limit);
      if (!pending.ok())
      {
        return boxpp::Outcome<std::uint32_t>::fail(*pending.failure);
      }
      std::uint32_t posted = 0;
      for (const LedgerPostingData& posting : *pending.value)
      {
        const PostingAnswer answer = postLocked(tx, ledger, posting);
        if (answer.verdict() == billing_api::PostingVerdict::Posted)
        {
          ++posted;
        }
        if (answer.verdict() == billing_api::PostingVerdict::Refused && onRefused)
        {
          if (const std::optional<boxpp::Failure> handled = onRefused(tx, posting, answer))
          {
            return boxpp::Outcome<std::uint32_t>::fail(*handled);
          }
        }
      }
      return boxpp::Outcome<std::uint32_t>::of(posted);
    });
}

} // namespace billing::ledger
