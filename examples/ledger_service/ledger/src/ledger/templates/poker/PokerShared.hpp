#pragma once

// What several poker templates share. Private to the poker module (ledger/src/templates/poker/);
// the public API is ledger/templates/poker.h.

#include "ledger/templates/Common.hpp"

#include <string>
#include <vector>

namespace ledger::templates::poker
{

// A journal entry that moves the whole balance of `fromAccount` to `toAccount` and closes
// `fromAccount`; refused when `fromAccount` is already closed (`what`: "already closed").
Result<JournalEntrySpec> drainAndClose(JournalTemplate journalTemplate,
                                       UpdateBalanceReason reason,
                                       const IdempotencyKey& idempotencyKey,
                                       const std::vector<JournalEntryLink>& links,
                                       const Account& fromAccount,
                                       const Account& toAccount,
                                       const std::string& what) noexcept;

} // namespace ledger::templates::poker
