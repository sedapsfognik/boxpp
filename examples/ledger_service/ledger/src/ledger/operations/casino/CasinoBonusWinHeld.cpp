#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"
#include "ledger/operations/casino/CasinoWallets.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"

namespace ledger::operations::casino
{

Result<JournalEntrySpec> bonusWinHeld(const CasinoBonusWinHeld& request) noexcept
{
  // The bonus's money config is the win's: the request names no other.
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const CasinoWallet wallet      = walletOf(request.player_id(), moneyConfig, request.bonus_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::CasinoBonusWinHeld,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {bonusLink(request.bonus_id())},
      .transfers         = {transfer(availableAccount, wallet.winnings(), request.funds().amount())},
      .reads             = walletReads(wallet),
      .planner_input     = "hold",
    },
    [wallet](const BalanceView& balances) noexcept
    {
      return bonusStateOf(balances, wallet) == CasinoBonusState::Active ? planned({}) : rejected("the bonus is not active");
    });
}

} // namespace ledger::operations::casino
