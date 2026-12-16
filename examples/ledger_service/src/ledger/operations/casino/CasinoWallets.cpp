#include "ledger/operations/casino/CasinoWallets.hpp"

#include "CasinoWalletValidator.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/casino/BonusMoneyConfigs.hpp"

namespace ledger::operations::casino
{

CasinoWallet walletOf(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return expectValid(CasinoWalletValidator::create({
                       .restricted       = playerBonusDepositAccount(playerId, moneyConfig, bonusId),
                       .winnings         = playerBonusWinningsAccount(playerId, moneyConfig, bonusId),
                       .allowance        = bonusAllowanceAccount(playerId, allowanceMoneyConfig(moneyConfig.currency_id()), bonusId),
                       .allowance_source = bonusControlSourceAccount(allowanceMoneyConfig(moneyConfig.currency_id()), playerId),
                       .live             = bonusLiveAccount(playerId, slotMoneyConfig(moneyConfig.currency_id()), bonusId),
                       .slot             = bonusLiveSlotAccount(playerId, slotMoneyConfig(moneyConfig.currency_id())),
                       .slot_source      = bonusControlSourceAccount(slotMoneyConfig(moneyConfig.currency_id()), playerId),
                     }),
                     "a casino wallet");
}

std::vector<Account> walletReads(const CasinoWallet& wallet, std::initializer_list<Account> more) noexcept
{
  std::vector<Account> reads{
    wallet.restricted(), wallet.winnings(), wallet.allowance(), wallet.allowance_source(), wallet.live(), wallet.slot(), wallet.slot_source()};
  reads.insert(reads.end(), more.begin(), more.end());
  return reads;
}

CasinoBonusState bonusStateOf(const BalanceView& balances, const CasinoWallet& wallet) noexcept
{
  if (balances.status(wallet.live()) != AccountStatus::Open)
  {
    return balances.status(wallet.allowance()) == AccountStatus::Open ? CasinoBonusState::Completed : CasinoBonusState::Cancelled;
  }

  return balances.balance(wallet.live()) == 1 ? CasinoBonusState::Active : CasinoBonusState::NotActive;
}

} // namespace ledger::operations::casino
