#include "ledger/core/Made.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Spec.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"

namespace ledger::templates::casino
{

Result<JournalEntrySpec> depositReserved(const CasinoDepositReserved& request) noexcept
{
  const auto key = made(IdempotencyKey::create("casino-deposit:" + request.deposit_id().value() + ":reserve"));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const MoneyConfig moneyConfig    = moneyConfigOf(request.funds());
  const Account availableAccount   = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account reservationAccount = playerBonusDepositAccount(request.player_id(), moneyConfig, request.deposit_id());
  return spec({
    .template_id      = JournalTemplate::CasinoDepositReserved,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::CasinoDepositReserved,
    .idempotency_key  = *key.value,
    .links            = {paymentTransactionLink(request.deposit_id())},
    .transfers        = {transfer(availableAccount, reservationAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::casino
