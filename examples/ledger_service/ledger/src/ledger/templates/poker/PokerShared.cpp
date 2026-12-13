#include "PokerShared.hpp"

#include "ledger/templates/Chart.hpp"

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
  return spec(
    {
      .template_id      = journalTemplate,
      .template_version = chart::version1(),
      .reason_id        = reason,
      .idempotency_key  = idempotencyKey,
      .links            = links,
      .reads            = {fromAccount, toAccount},
      .planner_input    = toText(fromAccount) + "->" + toText(toAccount),
      .close_after      = {fromAccount},
    },
    [fromAccount, toAccount, what](const BalanceView& v) noexcept
    {
      return v.status(fromAccount) == AccountStatus::Open ? moves({transferIfAny(fromAccount, toAccount, v.balance(fromAccount))})
                                                          : rejected(what + ": already closed");
    });
}

} // namespace ledger::templates::poker
