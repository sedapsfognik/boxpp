#include "ledger/core/AsCents.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/PaymentLinks.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "ledger/templates/payments/PlannerInput.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace ledger::templates::deposit
{

Result<JournalEntrySpec> chargedBack(const DepositChargedBack& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  // A uuid (36), ":chargeback:" (12) and a RefId (at most 64) always fit an IdempotencyKey (128).
  const IdempotencyKey key =
    expectValid(IdempotencyKey::create(request.transaction_id().value() + ":chargeback:" + request.provider_status().value()), "chargeback idempotency key");
  const PositiveCents amount     = request.funds().amount();
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account clearingAccount  = providerClearingAccount(request.provider(), moneyConfig);
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::DepositChargedBack,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DepositChargedBack,
      .idempotency_key  = key,
      .links            = payments::links(request.transaction_id(), std::nullopt, request.provider_tx_id()),
      .reads            = {availableAccount, debtAccount, clearingAccount},
      .planner_input =
        payments::plannerInput({std::to_string(request.player_id().value()), ledger_api::toStringStd(request.provider()), std::to_string(amount.value())}),
    },
    [amount, availableAccount, debtAccount, clearingAccount](const BalanceView& balances) noexcept
    {
      const Cents fromAvailable = std::min(asCents(amount), std::max(asCents(0), balances.balance(availableAccount)));
      return moves(
        {transferIfAny(availableAccount, clearingAccount, fromAvailable), transferIfAny(debtAccount, clearingAccount, asCents(amount - fromAvailable))});
    });
}

} // namespace ledger::templates::deposit
