#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/payments/PaymentKeys.hpp"
#include "ledger/templates/payments/PaymentLinks.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"

#include <optional>

namespace ledger::templates::deposit
{

Result<JournalEntrySpec> held(const DepositHeld& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const IdempotencyKey key      = payments::idempotencyKey(request.transaction_id(), extras, "deposit_held");
  const Account clearingAccount = providerClearingAccount(request.provider(), moneyConfig);
  const Account holdAccount     = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return journalEntrySpec({
    .template_id      = JournalTemplate::DepositHeld,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::DepositHeld,
    .idempotency_key  = key,
    .links            = payments::links(request.transaction_id(), payments::stateRowIdOf(extras), request.provider_tx_id()),
    .transfers        = {transfer(clearingAccount, holdAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::deposit
