#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/DebtRepayment.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <string>

namespace ledger::templates::debt
{

Result<JournalEntrySpec> writtenOff(const DebtWrittenOff& request) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account badDebtAccount   = houseBadDebtExpenseAccount(moneyConfig);
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::DebtWrittenOff,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DebtWrittenOff,
      .idempotency_key  = request.idempotency_key(),
      .actor            = request.actor(),
      .comment          = request.comment(),
      .reads            = {debtAccount, badDebtAccount},
      .planner_input    = std::to_string(request.player_id().value()),
    },
    [debtAccount, badDebtAccount](const BalanceView& balances) noexcept
    {
      const Amount owed = payments::debtOf(balances, debtAccount);
      return owed == 0 ? rejected("no debt to write off") : moves({transferIfAny(badDebtAccount, debtAccount, owed)});
    });
}

} // namespace ledger::templates::debt
