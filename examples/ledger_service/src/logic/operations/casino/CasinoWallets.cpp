#include "logic/operations/casino/CasinoWallets.hpp"

#include "CasinoWalletValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/casino/BonusMoneyConfigs.hpp"

namespace ledger::operations::casino
{

CasinoWallet getWallet(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return expectValid(CasinoWalletValidator::create({
                       .restricted       = getPlayerBonusDepositAccount(playerId, moneyConfig, bonusId),
                       .winnings         = getPlayerBonusWinningsAccount(playerId, moneyConfig, bonusId),
                       .allowance        = getBonusAllowanceAccount(playerId, getAllowanceMoneyConfig(moneyConfig.currency_id()), bonusId),
                       .allowance_source = getBonusControlSourceAccount(getAllowanceMoneyConfig(moneyConfig.currency_id()), playerId),
                       .live             = getBonusLiveAccount(playerId, getSlotMoneyConfig(moneyConfig.currency_id()), bonusId),
                       .slot             = getBonusLiveSlotAccount(playerId, getSlotMoneyConfig(moneyConfig.currency_id())),
                       .slot_source      = getBonusControlSourceAccount(getSlotMoneyConfig(moneyConfig.currency_id()), playerId),
                     }),
                     "a casino wallet");
}

std::vector<Account> getWalletReads(const CasinoWallet& wallet, std::initializer_list<Account> more) noexcept
{
  std::vector<Account> reads{
    wallet.restricted(), wallet.winnings(), wallet.allowance(), wallet.allowance_source(), wallet.live(), wallet.slot(), wallet.slot_source()};
  reads.insert(reads.end(), more.begin(), more.end());
  return reads;
}

CasinoBonusState getBonusState(const BalanceView& balances, const CasinoWallet& wallet) noexcept
{
  if (balances.getStatus(wallet.live()) != AccountStatus::Open)
  {
    return balances.getStatus(wallet.allowance()) == AccountStatus::Open ? CasinoBonusState::Completed : CasinoBonusState::Cancelled;
  }

  return balances.getBalance(wallet.live()) == 1 ? CasinoBonusState::Active : CasinoBonusState::NotActive;
}

} // namespace ledger::operations::casino
