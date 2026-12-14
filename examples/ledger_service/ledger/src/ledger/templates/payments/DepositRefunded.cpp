#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/PaymentKeys.hpp"
#include "ledger/templates/payments/PaymentLinks.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "ledger/templates/payments/PlannerInput.hpp"

#include <optional>
#include <string>

namespace ledger::templates::deposit
{

Result<JournalEntrySpec> refunded(const DepositRefunded& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "deposit_refunded");
  const std::string transaction  = request.transaction_id().value();
  const Account holdAccount      = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  const Account clearingAccount  = providerClearingAccount(request.provider(), moneyConfig);
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::DepositRefunded,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = key,
      .links            = payments::links(request.transaction_id(), payments::stateRowIdOf(extras), request.provider_tx_id()),
      .reads            = {holdAccount, clearingAccount},
      .planner_input    = payments::plannerInput({std::to_string(request.player_id().value()), transaction, ledger_api::toStringStd(request.provider())}),
      .close_after      = {holdAccount},
    },
    [holdAccount, clearingAccount, transaction](const BalanceView& balances) noexcept
    {
      const Amount held = balances.balance(holdAccount);
      return held <= 0 ? rejected("nothing held for " + transaction) : moves({transferIfAny(holdAccount, clearingAccount, held)});
    });
}

} // namespace ledger::templates::deposit
