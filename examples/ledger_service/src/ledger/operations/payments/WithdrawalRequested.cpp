#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/PaymentKeys.hpp"
#include "ledger/operations/payments/PaymentLinks.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"

#include <optional>
#include <vector>

namespace ledger::operations::withdrawal
{

Result<JournalEntrySpec> requested(const WithdrawalRequested& request) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<Funds>& bonusForfeiture = request.bonus_forfeiture();
  if (!inMoneyConfig(bonusForfeiture, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail("the bonus forfeiture must be in the withdrawal's money type and currency");
  }

  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), "withdrawal_requested");
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const TransferLine withdrawn   = transfer(availableAccount, playerPendingWithdrawalAccount(request.player_id(), moneyConfig), request.funds().amount());
  return journalEntrySpec({
    .operation_id      = LedgerOperation::WithdrawalRequested,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::WithdrawalRequestByPlayer,
    .idempotency_key   = key,
    .links             = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers =
      bonusForfeiture
        ? std::vector<TransferLine>{withdrawn,
                                    transfer(availableAccount, houseBonusForfeitAccount(moneyConfig, request.player_id()), bonusForfeiture->amount())}
        : std::vector<TransferLine>{withdrawn},
  });
}

} // namespace ledger::operations::withdrawal
