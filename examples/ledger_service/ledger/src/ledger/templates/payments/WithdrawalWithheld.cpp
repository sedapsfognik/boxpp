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

Result<JournalEntrySpec> withheld(const WithdrawalWithheld& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const IdempotencyKey key      = payments::idempotencyKey(request.transaction_id(), "withdrawal_withheld");
  const Account pendingAccount  = playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Account withheldAccount = playerWithheldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return journalEntrySpec({
    .template_id      = JournalTemplate::WithdrawalWithheld,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = key,
    .links            = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers        = {transfer(pendingAccount, withheldAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::withdrawal
