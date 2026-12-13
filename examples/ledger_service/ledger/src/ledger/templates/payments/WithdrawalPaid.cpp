#include "PaymentsShared.hpp"
#include "generated/cpp/types/CountryCode.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>
#include <vector>

namespace ledger::templates::withdrawal
{

using payments::R;

R paid(const WithdrawalPaid& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<Funds>& feeToHouse      = request.fee_to_house();
  const std::optional<Funds> tax              = extras ? extras->tax() : std::nullopt;
  const std::optional<CountryCode> taxCountry = extras ? extras->tax_country() : std::nullopt;
  if (!payments::isIn(feeToHouse, moneyConfig) || !payments::isIn(tax, moneyConfig))
  {
    return R::fail("fee and tax must be in the withdrawal's money type and currency");
  }
  // Arithmetic on the amounts (an absent fee or tax is 0).
  const Amount amount = request.funds().amount().value();
  const Amount fee    = feeToHouse ? feeToHouse->amount().value() : 0;
  const Amount taxed  = tax ? tax->amount().value() : 0;
  // fee >= amount first, so amount - fee can't overflow; fee + tax could.
  if (fee < 0 || taxed < 0 || fee >= amount || taxed >= amount - fee)
  {
    return R::fail("fee and tax must be >= 0 and below the amount");
  }
  if (taxed > 0 && !taxCountry)
  {
    return R::fail("tax needs a country");
  }
  const IdempotencyKey key     = payments::idempotencyKey(request.transaction_id(), extras, "withdrawal_paid");
  const Account pendingAccount = playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const auto paidOut           = transfer(pendingAccount, providerClearingAccount(request.provider(), moneyConfig), amount - fee - taxed);
  if (!paidOut.value)
  {
    return R::fail(paidOut.error);
  }
  // The fee and the tax only when there are some: a transfer moves something.
  const std::vector<TransferLine> transfers = [&paidOut, &feeToHouse, &tax, &taxCountry, &pendingAccount, &moneyConfig]() noexcept
  {
    std::vector<TransferLine> lines{*paidOut.value};
    if (feeToHouse)
    {
      lines.push_back(transfer(pendingAccount, houseFeeIncomeAccount(moneyConfig), feeToHouse->amount()));
    }
    if (tax && taxCountry)
    {
      lines.push_back(transfer(pendingAccount, taxPayableAccount(*taxCountry, moneyConfig), tax->amount()));
    }
    return lines;
  }();
  return spec({
    .template_id      = JournalTemplate::WithdrawalPaid,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::WithdrawalApproveByPp,
    .idempotency_key  = key,
    .links            = payments::links(request, extras),
    .transfers        = transfers,
  });
}

} // namespace ledger::templates::withdrawal
