#include "CasinoShared.hpp"
#include "ledger/templates/Chart.hpp"

namespace ledger::templates::casino
{

R depositReserved(const CasinoDepositReserved& request) noexcept
{
  const auto key = made(IdempotencyKey::create("casino-deposit:" + request.deposit_id().value() + ":reserve"));
  if (!key.value)
  {
    return R::fail(key.error);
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
