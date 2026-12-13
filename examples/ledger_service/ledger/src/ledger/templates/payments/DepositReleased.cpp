#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>
#include <string>

namespace ledger::templates::deposit
{

using payments::R;

R released(const DepositReleased& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "deposit_released");
  const std::string transaction  = request.transaction_id().value();
  const Account holdAccount      = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return spec(
    {
      .template_id      = JournalTemplate::DepositReleased,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DepositReleased,
      .idempotency_key  = key,
      .links            = payments::links(request, extras),
      .reads            = {holdAccount, debtAccount, availableAccount},
      .planner_input    = payments::plannerInput({std::to_string(request.player_id().value()), transaction}),
      .close_after      = {holdAccount},
    },
    [holdAccount, debtAccount, availableAccount, transaction](const BalanceView& v) noexcept
    {
      // Nothing held (0 or less) is no PositiveCents.
      const auto held = made(PositiveCents::create(v.balance(holdAccount)));
      return held.value ? payments::creditRepayingDebt(v, holdAccount, debtAccount, availableAccount, *held.value)
                        : rejected("nothing held for " + transaction);
    });
}

} // namespace ledger::templates::deposit
