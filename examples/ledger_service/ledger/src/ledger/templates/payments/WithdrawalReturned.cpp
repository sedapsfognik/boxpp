#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/PaymentKeys.hpp"
#include "ledger/templates/payments/PaymentLinks.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>

namespace ledger::templates::withdrawal
{

Result<JournalEntrySpec> returned(const WithdrawalReturned& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), extras, "withdrawal_returned");
  const Account pendingAccount   = playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec({
    .template_id      = JournalTemplate::WithdrawalReturned,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = key,
    .links            = payments::links(request.transaction_id(), payments::stateRowIdOf(extras), request.provider_tx_id()),
    .transfers        = {transfer(pendingAccount, availableAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::withdrawal
