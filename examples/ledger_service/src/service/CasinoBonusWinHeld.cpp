#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/casino/CasinoWallets.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoBonusWinHeld(const CasinoBonusWinHeld& request) noexcept
{
  return getReceiptOfPosting(planCasinoBonusWinHeld(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCasinoBonusWinHeld(const CasinoBonusWinHeld& request) noexcept
{
  // The bonus's money config is the win's: the request names no other.
  const MoneyConfig moneyConfig  = ledger::operations::getMoneyConfig(request.funds());
  const CasinoWallet wallet      = ledger::operations::casino::getWallet(request.player_id(), moneyConfig, request.bonus_id());
  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::CasinoBonusWinHeld,
      .operation_version = ledger::chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {ledger::operations::getBonusLink(request.bonus_id())},
      .transfers         = {ledger::operations::transfer(availableAccount, wallet.winnings(), request.funds().amount())},
      .reads             = ledger::operations::casino::getWalletReads(wallet),
      .planner_input     = "hold",
    },
    [wallet](const ledger::BalanceView& balances) noexcept
    {
      return ledger::operations::casino::getBonusState(balances, wallet) == ledger::CasinoBonusState::Active ? ledger::planned({})
                                                                                                             : ledger::rejected("the bonus is not active");
    });
}
