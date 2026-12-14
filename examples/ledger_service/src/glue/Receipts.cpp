#include "src/glue/Receipts.hpp"

#include "generated/cpp/models/ReceiptValidator.hpp"
#include "generated/cpp/models/core/PostingOutcomeValidator.hpp"
#include "ledger/core/Certain.hpp"
#include "ledger/core/Words.hpp"
#include "src/glue/LedgerLifetime.hpp"
#include "src/glue/RefusalText.hpp"

namespace ledger_service
{

Receipt receiptOf(const PostingOutcome& outcome) noexcept
{
  return outcome.result() == ledger::PostingResult::RetryTransaction ? refusedReceipt(ledger::PostingResult::Unavailable, refusalText(outcome))
                                                                     : PostingOutcomeValidator::toReceipt(outcome);
}

Receipt receiptOfPosting(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept
{
  return receiptOf(engine().post(spec));
}

Receipt refusedReceipt(const ledger::PostingResult result, const std::string& why) noexcept
{
  return ledger::certain(ReceiptValidator::create({
                           .result = result,
                           .error  = ledger::refusal(why.empty() ? ledger_api::toStringStd(result) : why),
                         }),
                         "a refused item's Receipt");
}

} // namespace ledger_service
