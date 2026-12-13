#include "CasinoShared.hpp"
#include "ledger/templates/Chart.hpp"

namespace ledger::templates::casino
{

R bonusWinHeld(const CasinoBonusWinHeld& request) noexcept
{
  // The bonus's money config is the win's: the request names no other.
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const CasinoWallet wallet      = walletOf(request.player_id(), moneyConfig, request.bonus_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBonusWinHeld,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {bonusLink(request.bonus_id())},
      .transfers        = {transfer(availableAccount, wallet.winnings(), request.funds().amount())},
      .reads            = walletReads(wallet),
      .planner_input    = "hold",
    },
    [wallet](const BalanceView& v) noexcept
    {
      return stateOf(v, wallet) == BonusState::Active ? planned({}) : rejected("the bonus is not active");
    });
}

} // namespace ledger::templates::casino
