#include "PaymentsShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>

namespace ledger::templates::funds
{

using payments::R;

R confiscated(const FundsConfiscated& request) noexcept
{
  const MoneyConfig moneyConfig            = moneyConfigOf(request.funds());
  const std::optional<Account> fromAccount = [&request, &moneyConfig]() noexcept -> std::optional<Account>
  {
    switch (request.from())
    {
      case ledger_api::ConfiscatedFrom::Available:
        return playerAvailableAccount(request.player_id(), moneyConfig);
      case ledger_api::ConfiscatedFrom::PendingWithdrawal:
        return playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
      case ledger_api::ConfiscatedFrom::Withheld:
        if (request.transaction_id())
        {
          return playerWithheldAccount(request.player_id(), moneyConfig, *request.transaction_id());
        }
        break;
      default:
        break;
    }
    return std::nullopt;
  }();
  if (!fromAccount)
  {
    return R::fail("a withheld confiscation names the withdrawal's transaction");
  }
  return spec({
    .template_id      = JournalTemplate::FundsConfiscated,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::FundsConfiscated,
    .idempotency_key  = request.idempotency_key(),
    .actor            = request.actor(),
    .comment          = request.comment(),
    .transfers        = {transfer(*fromAccount, houseConfiscationAccount(moneyConfig), request.funds().amount())},
  });
}

} // namespace ledger::templates::funds
