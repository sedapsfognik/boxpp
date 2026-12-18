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
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transaction_id(), "deposit_held");
  const Account clearingAccount    = ledger::operations::getPspClearingAccount(request.provider(), moneyConfig, request.transaction_id());
  const Account holdAccount        = ledger::operations::getPlayerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::DepositHeld,
    .operation_version = ledger::chart::version1(),
    .reason_id         = ledger::UpdateBalanceReason::DepositHeld,
    .idempotency_key   = key,
    .links             = ledger::operations::payments::getLinks(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers         = {ledger::operations::transfer(clearingAccount, holdAccount, request.funds().amount())},
  });
}
