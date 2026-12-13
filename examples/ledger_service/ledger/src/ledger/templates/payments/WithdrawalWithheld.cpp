#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>

namespace ledger::templates::withdrawal
{

using payments::R;

R withheld(const WithdrawalWithheld& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const IdempotencyKey key      = payments::idempotencyKey(request.transaction_id(), extras, "withdrawal_withheld");
  const Account pendingAccount  = playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Account withheldAccount = playerWithheldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return spec({
    .template_id      = JournalTemplate::WithdrawalWithheld,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = key,
    .links            = payments::links(request, extras),
    .transfers        = {transfer(pendingAccount, withheldAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::withdrawal
