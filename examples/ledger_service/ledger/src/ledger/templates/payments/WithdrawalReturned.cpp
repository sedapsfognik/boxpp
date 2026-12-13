#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>

namespace ledger::templates::withdrawal
{

using payments::R;

R returned(const WithdrawalReturned& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "withdrawal_returned");
  const Account pendingAccount   = playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return spec({
    .template_id      = JournalTemplate::WithdrawalReturned,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = key,
    .links            = payments::links(request, extras),
    .transfers        = {transfer(pendingAccount, availableAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::withdrawal
