#include "ledger/core/AsResult.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"

namespace ledger::templates::casino
{

Result<JournalEntrySpec> depositReleased(const CasinoDepositReleased& request) noexcept
{
  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("casino-deposit:" + request.deposit_id().value() + ":release"));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const MoneyConfig& moneyConfig   = request.money_config();
  const Account reservationAccount = playerBonusDepositAccount(request.player_id(), moneyConfig, request.deposit_id());
  const Account availableAccount   = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::CasinoDepositReleased,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::CasinoDepositReleased,
      .idempotency_key  = *key.value,
      .links            = {paymentTransactionLink(request.deposit_id())},
      .reads            = {reservationAccount, availableAccount},
      .planner_input    = "release",
      .close_after      = {reservationAccount},
    },
    [reservationAccount, availableAccount](const BalanceView& balances) noexcept
    {
      return balances.status(reservationAccount) == AccountStatus::Open
               ? moves({transferIfAny(reservationAccount, availableAccount, balances.balance(reservationAccount))})
               : rejected("the deposit's reservation is already used by a bonus or released");
    });
}

} // namespace ledger::templates::casino
