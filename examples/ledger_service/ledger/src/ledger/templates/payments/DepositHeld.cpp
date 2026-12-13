#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>

namespace ledger::templates::deposit
{

using payments::R;

R held(const DepositHeld& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const IdempotencyKey key      = payments::idempotencyKey(request.transaction_id(), extras, "deposit_held");
  const Account clearingAccount = providerClearingAccount(request.provider(), moneyConfig);
  const Account holdAccount     = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return spec({
    .template_id      = JournalTemplate::DepositHeld,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::DepositHeld,
    .idempotency_key  = key,
    .links            = payments::links(request, extras),
    .transfers        = {transfer(clearingAccount, holdAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::deposit
