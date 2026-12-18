#pragma once

#include "Account.hpp"
#include "JournalEntryLink.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"

#include <string>
#include <vector>

namespace ledger::operations::poker
{

// A journal entry that moves the whole balance of `fromAccount` to `toAccount` and closes
// `fromAccount`; refused when `fromAccount` is already closed (`what`: "already closed").
Result<JournalEntrySpec> drainAndClose(LedgerOperation ledgerOperation,
                                       UpdateBalanceReason reason,
                                       const IdempotencyKey& getIdempotencyKey,
                                       const std::vector<JournalEntryLink>& links,
                                       const Account& fromAccount,
                                       const Account& toAccount,
                                       const std::string& what) noexcept;

} // namespace ledger::operations::poker
