#include "ledger/core/AsResult.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/DebtRepayment.hpp"
#include "ledger/templates/payments/PaymentKeys.hpp"
#include "ledger/templates/payments/PaymentLinks.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "ledger/templates/payments/PlannerInput.hpp"

#include <optional>
#include <string>

namespace ledger::templates::deposit
{

Result<JournalEntrySpec> released(const DepositReleased& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "deposit_released");
  const std::string transaction  = request.transaction_id().value();
  const Account holdAccount      = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::DepositReleased,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DepositReleased,
      .idempotency_key  = key,
      .links            = payments::links(request.transaction_id(), payments::stateRowIdOf(extras), request.provider_tx_id()),
      .reads            = {holdAccount, debtAccount, availableAccount},
      .planner_input    = payments::plannerInput({std::to_string(request.player_id().value()), transaction}),
      .close_after      = {holdAccount},
    },
    [holdAccount, debtAccount, availableAccount, transaction](const BalanceView& balances) noexcept
    {
      // Nothing held (0 or less) is no PositiveCents.
      const Result<PositiveCents> held = asResult(PositiveCents::create(balances.balance(holdAccount).value()));
      return held.value ? payments::creditRepayingDebt(balances, holdAccount, debtAccount, availableAccount, *held.value)
                        : rejected("nothing held for " + transaction);
    });
}

} // namespace ledger::templates::deposit
