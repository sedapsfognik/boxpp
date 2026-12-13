#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>
#include <vector>

namespace ledger::templates::withdrawal
{

using payments::R;

R requested(const WithdrawalRequested& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<Funds>& bonusForfeiture = request.bonus_forfeiture();
  if (!payments::isIn(bonusForfeiture, moneyConfig))
  {
    return R::fail("the bonus forfeiture must be in the withdrawal's money type and currency");
  }
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "withdrawal_requested");
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const TransferLine withdrawn   = transfer(availableAccount, playerPendingWithdrawalAccount(request.player_id(), moneyConfig), request.funds().amount());
  return spec({
    .template_id      = JournalTemplate::WithdrawalRequested,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::WithdrawalRequestByPlayer,
    .idempotency_key  = key,
    .links            = payments::links(request, extras),
    .transfers        = bonusForfeiture
                          ? std::vector<TransferLine>{withdrawn, transfer(availableAccount, houseBonusForfeitAccount(moneyConfig), bonusForfeiture->amount())}
                          : std::vector<TransferLine>{withdrawn},
  });
}

} // namespace ledger::templates::withdrawal
