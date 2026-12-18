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
#include <vector>

Receipt LedgerService::withdrawalRequested(const WithdrawalRequested& request) noexcept
{
  return getReceiptOfPosting(planWithdrawalRequested(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planWithdrawalRequested(const WithdrawalRequested& request) noexcept
{
  const MoneyConfig moneyConfig               = ledger::operations::getMoneyConfig(request.funds());
  const std::optional<Funds>& bonusForfeiture = request.bonusForfeiture();
  if (!ledger::operations::inMoneyConfig(bonusForfeiture, moneyConfig))
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("the bonus forfeiture must be in the withdrawal's money type and currency");
  }

  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transactionId(), "withdrawal_requested");
  const Account availableAccount   = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);

  const TransferLine withdrawn = ledger::operations::transfer(
    availableAccount, ledger::operations::getPlayerPendingWithdrawalAccount(request.playerId(), moneyConfig), request.funds().amount());

  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::WithdrawalRequested,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = ledger::UpdateBalanceReason::WithdrawalRequestByPlayer,
    .idempotencyKey   = key,
    .links            = ledger::operations::payments::getLinks(request.transactionId(), request.stateRowId(), request.providerTxId()),
    .transfers        = bonusForfeiture
                          ? std::vector<TransferLine>{withdrawn,
                                                      ledger::operations::transfer(availableAccount,
                                                                            ledger::operations::getHouseBonusForfeitAccount(moneyConfig, request.playerId()),
                                                                            bonusForfeiture->amount())}
                          : std::vector<TransferLine>{withdrawn},
  });
}
