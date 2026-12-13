#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <string>

namespace ledger::templates::debt
{

using payments::R;

R writtenOff(const DebtWrittenOff& request) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account badDebtAccount   = houseBadDebtExpenseAccount(moneyConfig);
  return spec(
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
    [debtAccount, badDebtAccount](const BalanceView& v) noexcept
    {
      const Amount owed = payments::debtOf(v, debtAccount);
      return owed == 0 ? rejected("no debt to write off") : moves({transferIfAny(badDebtAccount, debtAccount, owed)});
    });
}

} // namespace ledger::templates::debt
