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
      return getPlayerAvailableAccount(request.playerId(), moneyConfig);
    case ledger_api::ConfiscatedFrom::PendingWithdrawal:
      return getPlayerPendingWithdrawalAccount(request.playerId(), moneyConfig);
    case ledger_api::ConfiscatedFrom::Withheld:
      if (request.transactionId())
      {
        return getPlayerWithheldAccount(request.playerId(), moneyConfig, *request.transactionId());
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
    .operationId      = ledger::LedgerOperation::FundsConfiscated,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = ledger::UpdateBalanceReason::FundsConfiscated,
    .idempotencyKey   = request.idempotencyKey(),
    .actor            = request.actor(),
    .comment          = request.comment(),
    .transfers        = {ledger::operations::transfer(
      *fromAccount, ledger::operations::getHouseConfiscationAccount(moneyConfig, request.playerId()), request.funds().amount())},
  });
}
