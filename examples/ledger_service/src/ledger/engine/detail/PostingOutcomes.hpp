#pragma once

// The engine's answers to a posting (the protocol's PostingOutcome), for Ledger and PostingRun.

#include "PostingOutcome.hpp"
#include "generated/cpp/boxpp/StorageFailure.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <string>

namespace ledger
{

// A posting's answer from its fields. One its model refuses (it can't: its parts are models
// already) is refused as Invalid, and nothing is committed.
PostingOutcome outcomeOf(const PostingOutcome::Fields& fields) noexcept;

// An answer without transfers or balances: a refusal with its words, or AlreadyPosted with the
// journal entry posted before.
PostingOutcome outcome(PostingResult result, const std::string& why = {}, const std::optional<JournalEntryId>& journalEntryId = std::nullopt) noexcept;

// A storage failure inside a posting: a dead transaction is retried, anything else is Unavailable.
PostingOutcome storageOutcome(const boxpp::StorageFailure& failure) noexcept;

} // namespace ledger
