#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

#include <optional>

Receipt LedgerService::fundsConfiscated(const FundsConfiscated& request) noexcept
{
  return getReceiptOfPosting(planFundsConfiscated(request));
}

namespace ledger::operations::funds
{

namespace
{

// The account the money is taken from; nullopt for a withheld withdrawal without its transaction.
std::optional<Account> getConfiscatedFrom(const FundsConfiscated& request, const MoneyConfig& moneyConfig) noexcept
{
  switch (request.from())
  {
    case ledger_api::ConfiscatedFrom::Available:
      return getPlayerAvailableAccount(request.player_id(), moneyConfig);
    case ledger_api::ConfiscatedFrom::PendingWithdrawal:
      return getPlayerPendingWithdrawalAccount(request.player_id(), moneyConfig);
    case ledger_api::ConfiscatedFrom::Withheld:
      if (request.transaction_id())
      {
        return getPlayerWithheldAccount(request.player_id(), moneyConfig, *request.transaction_id());
      }

      break;
    default:
      break;
  }

  return std::nullopt;
}

} // namespace

} // namespace ledger::operations::funds

ledger::Result<ledger::JournalEntrySpec> LedgerService::planFundsConfiscated(const FundsConfiscated& request) noexcept
{
  const MoneyConfig moneyConfig            = ledger::operations::getMoneyConfig(request.funds());
  const std::optional<Account> fromAccount = ledger::operations::funds::getConfiscatedFrom(request, moneyConfig);
  if (!fromAccount)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("a withheld confiscation names the withdrawal's transaction");
  }

  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::FundsConfiscated,
    .operation_version = ledger::chart::version1(),
    .reason_id         = ledger::UpdateBalanceReason::FundsConfiscated,
    .idempotency_key   = request.idempotency_key(),
    .actor             = request.actor(),
    .comment           = request.comment(),
    .transfers         = {ledger::operations::transfer(
      *fromAccount, ledger::operations::getHouseConfiscationAccount(moneyConfig, request.player_id()), request.funds().amount())},
  });
}
