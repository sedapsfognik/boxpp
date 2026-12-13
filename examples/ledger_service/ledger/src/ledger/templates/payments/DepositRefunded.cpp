#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>
#include <string>

namespace ledger::templates::deposit
{

using payments::R;

R refunded(const DepositRefunded& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "deposit_refunded");
  const std::string transaction  = request.transaction_id().value();
  const Account holdAccount      = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  const Account clearingAccount  = providerClearingAccount(request.provider(), moneyConfig);
  return spec(
    {
      .template_id      = JournalTemplate::DepositRefunded,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = key,
      .links            = payments::links(request, extras),
      .reads            = {holdAccount, clearingAccount},
      .planner_input    = payments::plannerInput({std::to_string(request.player_id().value()), transaction, ledger_api::toStringStd(request.provider())}),
      .close_after      = {holdAccount},
    },
    [holdAccount, clearingAccount, transaction](const BalanceView& v) noexcept
    {
      const Amount held = v.balance(holdAccount);
      return held <= 0 ? rejected("nothing held for " + transaction) : moves({transferIfAny(holdAccount, clearingAccount, held)});
    });
}

} // namespace ledger::templates::deposit
