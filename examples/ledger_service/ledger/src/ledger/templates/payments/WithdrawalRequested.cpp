#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/PaymentKeys.hpp"
#include "ledger/templates/payments/PaymentLinks.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>
#include <vector>

namespace ledger::templates::withdrawal
{

Result<JournalEntrySpec> requested(const WithdrawalRequested& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<Funds>& bonusForfeiture = request.bonus_forfeiture();
  if (!inMoneyConfig(bonusForfeiture, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail("the bonus forfeiture must be in the withdrawal's money type and currency");
  }
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "withdrawal_requested");
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const TransferLine withdrawn   = transfer(availableAccount, playerPendingWithdrawalAccount(request.player_id(), moneyConfig), request.funds().amount());
  return journalEntrySpec({
    .template_id      = JournalTemplate::WithdrawalRequested,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::WithdrawalRequestByPlayer,
    .idempotency_key  = key,
    .links            = payments::links(request.transaction_id(), payments::stateRowIdOf(extras), request.provider_tx_id()),
    .transfers        = bonusForfeiture
                          ? std::vector<TransferLine>{withdrawn, transfer(availableAccount, houseBonusForfeitAccount(moneyConfig), bonusForfeiture->amount())}
                          : std::vector<TransferLine>{withdrawn},
  });
}

} // namespace ledger::templates::withdrawal
