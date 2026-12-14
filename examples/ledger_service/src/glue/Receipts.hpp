#pragma once

// A posting's outcome as the HTTP answer for one item of a batch: the Receipt, which is the
// PostingOutcome's ancestor.

#include "generated/cpp/models/Receipt.hpp"
#include "generated/cpp/models/core/PostingOutcome.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"

#include <string>

namespace ledger_service
{

// A posting's outcome as one item's Receipt: Posted with the balances it left, AlreadyPosted with
// the first journal entry, NothingToPost, or the refusal with its words. RetryTransaction (only
// postInTransaction answers it) means the database stayed busy: Unavailable.
Receipt receiptOf(const PostingOutcome& outcome) noexcept;

// An operation's journal entry, posted, as its Receipt; an operation's refusal is Invalid.
Receipt receiptOfPosting(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept;

// An item the handler refuses before posting (Invalid, PreconditionFailed, Unavailable).
Receipt refusedReceipt(ledger::PostingResult result, const std::string& why) noexcept;

} // namespace ledger_service
