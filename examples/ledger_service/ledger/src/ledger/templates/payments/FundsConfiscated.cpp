#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>

namespace ledger::templates::funds
{

namespace
{

// The account the money is taken from; nullopt for a withheld withdrawal without its transaction.
std::optional<Account> confiscatedFrom(const FundsConfiscated& request, const MoneyConfig& moneyConfig) noexcept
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
}

} // namespace

Result<JournalEntrySpec> confiscated(const FundsConfiscated& request) noexcept
{
  const MoneyConfig moneyConfig            = moneyConfigOf(request.funds());
  const std::optional<Account> fromAccount = confiscatedFrom(request, moneyConfig);
  if (!fromAccount)
  {
    return Result<JournalEntrySpec>::fail("a withheld confiscation names the withdrawal's transaction");
  }
  return journalEntrySpec({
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
