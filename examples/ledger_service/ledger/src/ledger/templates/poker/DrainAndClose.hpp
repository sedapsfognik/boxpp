#pragma once

#include "Account.hpp"
#include "JournalEntryLink.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"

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
