#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>
#include <string>
#include <vector>

namespace ledger::templates::deposit
{

using payments::R;

R approved(const DepositApproved& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<Funds> houseAbsorbedFee = extras ? extras->house_absorbed_fee() : std::nullopt;
  if (!payments::isIn(houseAbsorbedFee, moneyConfig))
  {
    return R::fail("the absorbed fee must be in the deposit's money type and currency");
  }
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "deposit_approved");
  const PositiveCents amount     = request.funds().amount();
  const Account clearingAccount  = providerClearingAccount(request.provider(), moneyConfig);
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  // The fee the house absorbs, when there is one: the house pays it to the provider.
  const Account pspFeeAccount = housePspFeeExpenseAccount(moneyConfig, request.provider());
  const std::vector<TransferLine> feeTransfers =
    houseAbsorbedFee ? std::vector<TransferLine>{transfer(pspFeeAccount, clearingAccount, houseAbsorbedFee->amount())} : std::vector<TransferLine>{};
  return spec(
    {
      .template_id      = JournalTemplate::DepositApproved,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DepositApproveByPp,
      .idempotency_key  = key,
      .links            = payments::links(request, extras),
      .transfers        = feeTransfers,
      .reads            = {debtAccount, availableAccount, clearingAccount},
      .planner_input =
        payments::plannerInput({std::to_string(request.player_id().value()), ledger_api::toStringStd(request.provider()), std::to_string(amount.value())}),
    },
    [clearingAccount, debtAccount, availableAccount, amount](const BalanceView& v) noexcept
    {
      return payments::creditRepayingDebt(v, clearingAccount, debtAccount, availableAccount, amount);
    });
}

} // namespace ledger::templates::deposit
