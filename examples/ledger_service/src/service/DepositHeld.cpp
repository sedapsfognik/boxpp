#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/PaymentKeys.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

#include <optional>

Receipt LedgerService::depositHeld(const DepositHeld& request) noexcept
{
  return getReceiptOfPosting(planDepositHeld(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planDepositHeld(const DepositHeld& request) noexcept
{
  const MoneyConfig moneyConfig    = ledger::operations::getMoneyConfig(request.funds());
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transactionId(), "deposit_held");
  const Account clearingAccount    = ledger::operations::getPspClearingAccount(request.provider(), moneyConfig, request.transactionId());
  const Account holdAccount        = ledger::operations::getPlayerDepositHoldAccount(request.playerId(), moneyConfig, request.transactionId());
  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::DepositHeld,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = ledger::UpdateBalanceReason::DepositHeld,
    .idempotencyKey   = key,
    .links            = ledger::operations::payments::getLinks(request.transactionId(), request.stateRowId(), request.providerTxId()),
    .transfers        = {ledger::operations::transfer(clearingAccount, holdAccount, request.funds().amount())},
  });
}
