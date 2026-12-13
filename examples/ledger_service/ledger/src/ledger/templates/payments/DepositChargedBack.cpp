#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace ledger::templates::deposit
{

using payments::R;

R chargedBack(const DepositChargedBack& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  // A uuid (36), ":chargeback:" (12) and a RefId (at most 64) always fit an IdempotencyKey (128).
  const IdempotencyKey key =
    certain(IdempotencyKey::create(request.transaction_id().value() + ":chargeback:" + request.provider_status().value()), "chargeback idempotency key");
  const PositiveCents amount     = request.funds().amount();
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account clearingAccount  = providerClearingAccount(request.provider(), moneyConfig);
  return spec(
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
    [amount, availableAccount, debtAccount, clearingAccount](const BalanceView& v) noexcept
    {
      const Amount fromAvailable = std::min<Amount>(amount.value(), std::max<Amount>(0, v.balance(availableAccount)));
      return moves({transferIfAny(availableAccount, clearingAccount, fromAvailable), transferIfAny(debtAccount, clearingAccount, amount - fromAvailable)});
    });
}

} // namespace ledger::templates::deposit
