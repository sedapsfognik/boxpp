#include "ledger/templates/poker/DrainAndClose.hpp"

#include "ledger/core/Plans.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"

namespace ledger::templates::poker
{

Result<JournalEntrySpec> drainAndClose(const JournalTemplate journalTemplate,
                                       const UpdateBalanceReason reason,
                                       const IdempotencyKey& idempotencyKey,
                                       const std::vector<JournalEntryLink>& links,
                                       const Account& fromAccount,
                                       const Account& toAccount,
                                       const std::string& what) noexcept
{
  return journalEntrySpec(
    {
      .template_id      = journalTemplate,
      .template_version = chart::version1(),
      .reason_id        = reason,
      .idempotency_key  = idempotencyKey,
      .links            = links,
      .reads            = {fromAccount, toAccount},
      .planner_input    = stableText(fromAccount) + "->" + stableText(toAccount),
      .close_after      = {fromAccount},
    },
    [fromAccount, toAccount, what](const BalanceView& balances) noexcept
    {
      return balances.status(fromAccount) == AccountStatus::Open ? moves({transferIfAny(fromAccount, toAccount, balances.balance(fromAccount))})
                                                                 : rejected(what + ": already closed");
    });
}

} // namespace ledger::templates::poker
