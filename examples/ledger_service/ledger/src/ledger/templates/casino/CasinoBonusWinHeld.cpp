#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/casino/CasinoWallets.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"

namespace ledger::templates::casino
{

Result<JournalEntrySpec> bonusWinHeld(const CasinoBonusWinHeld& request) noexcept
{
  // The bonus's money config is the win's: the request names no other.
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const CasinoWallet wallet      = walletOf(request.player_id(), moneyConfig, request.bonus_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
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
    [wallet](const BalanceView& balances) noexcept
    {
      return bonusStateOf(balances, wallet) == CasinoBonusState::Active ? planned({}) : rejected("the bonus is not active");
    });
}

} // namespace ledger::templates::casino
