#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"

#include <optional>

namespace ledger::operations::funds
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
    .operation_id      = LedgerOperation::FundsConfiscated,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::FundsConfiscated,
    .idempotency_key   = request.idempotency_key(),
    .actor             = request.actor(),
    .comment           = request.comment(),
    .transfers         = {transfer(*fromAccount, houseConfiscationAccount(moneyConfig, request.player_id()), request.funds().amount())},
  });
}

} // namespace ledger::operations::funds
