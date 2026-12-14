#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/DebtRepayment.hpp"
#include "ledger/templates/payments/PaymentKeys.hpp"
#include "ledger/templates/payments/PaymentLinks.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "ledger/templates/payments/PlannerInput.hpp"

#include <optional>
#include <string>
#include <vector>

namespace ledger::templates::deposit
{

Result<JournalEntrySpec> approved(const DepositApproved& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<Funds> houseAbsorbedFee = extras ? extras->house_absorbed_fee() : std::nullopt;
  if (!inMoneyConfig(houseAbsorbedFee, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail("the absorbed fee must be in the deposit's money type and currency");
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
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::DepositApproved,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DepositApproveByPp,
      .idempotency_key  = key,
      .links            = payments::links(request.transaction_id(), payments::stateRowIdOf(extras), request.provider_tx_id()),
      .transfers        = feeTransfers,
      .reads            = {debtAccount, availableAccount, clearingAccount},
      .planner_input =
        payments::plannerInput({std::to_string(request.player_id().value()), ledger_api::toStringStd(request.provider()), std::to_string(amount.value())}),
    },
    [clearingAccount, debtAccount, availableAccount, amount](const BalanceView& balances) noexcept
    {
      return payments::creditRepayingDebt(balances, clearingAccount, debtAccount, availableAccount, amount);
    });
}

} // namespace ledger::templates::deposit
