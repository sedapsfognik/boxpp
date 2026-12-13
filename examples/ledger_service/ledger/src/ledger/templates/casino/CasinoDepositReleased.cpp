#include "CasinoShared.hpp"
#include "ledger/templates/Chart.hpp"

namespace ledger::templates::casino
{

R depositReleased(const CasinoDepositReleased& request) noexcept
{
  const auto key = made(IdempotencyKey::create("casino-deposit:" + request.deposit_id().value() + ":release"));
  if (!key.value)
  {
    return R::fail(key.error);
  }
  const MoneyConfig& moneyConfig   = request.money_config();
  const Account reservationAccount = playerBonusDepositAccount(request.player_id(), moneyConfig, request.deposit_id());
  const Account availableAccount   = playerAvailableAccount(request.player_id(), moneyConfig);
  return spec(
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
    [reservationAccount, availableAccount](const BalanceView& v) noexcept
    {
      return v.status(reservationAccount) == AccountStatus::Open ? moves({transferIfAny(reservationAccount, availableAccount, v.balance(reservationAccount))})
                                                                 : rejected("the deposit's reservation is already used by a bonus or released");
    });
}

} // namespace ledger::templates::casino
