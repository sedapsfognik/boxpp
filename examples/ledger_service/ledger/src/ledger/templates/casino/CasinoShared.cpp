#include "CasinoShared.hpp"

#include "CasinoWalletValidator.hpp"

namespace ledger::templates::casino
{

MoneyConfig allowanceMoneyConfig(const MoneyConfig& moneyConfig) noexcept
{
  return moneyConfigOf(MoneyType::Allowance, moneyConfig.currency_id());
}

MoneyConfig slotMoneyConfig(const Currency currency) noexcept
{
  return moneyConfigOf(MoneyType::BonusSlot, currency);
}

Result<IdempotencyKey> roundKey(const CasinoRound& round) noexcept
{
  return made(IdempotencyKey::create("casino:" + round.aggregator_tx_id().value()));
}

std::vector<JournalEntryLink> roundLinks(const CasinoRound& round) noexcept
{
  if (const auto& bonusId = round.bonus_id())
  {
    return {gameRoundLink(round.round_id()), aggregatorTxLink(round.aggregator_tx_id()), bonusLink(*bonusId)};
  }
  return {gameRoundLink(round.round_id()), aggregatorTxLink(round.aggregator_tx_id())};
}

CasinoWallet walletOf(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept
{
  return certain(CasinoWalletValidator::create({
                   .restricted       = playerBonusDepositAccount(playerId, moneyConfig, bonusId),
                   .winnings         = playerBonusWinningsAccount(playerId, moneyConfig, bonusId),
                   .allowance        = bonusAllowanceAccount(playerId, allowanceMoneyConfig(moneyConfig), bonusId),
                   .allowance_source = bonusControlSourceAccount(allowanceMoneyConfig(moneyConfig)),
                   .live             = bonusLiveAccount(playerId, slotMoneyConfig(moneyConfig.currency_id()), bonusId),
                   .slot             = bonusLiveSlotAccount(playerId, slotMoneyConfig(moneyConfig.currency_id())),
                   .slot_source      = bonusControlSourceAccount(slotMoneyConfig(moneyConfig.currency_id())),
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

bool inMoneyConfig(const MoneyConfig& moneyConfig, const std::optional<Funds>& funds) noexcept
{
  return !funds || moneyConfigOf(*funds) == moneyConfig;
}

std::string notInBonusMoneyConfig() noexcept
{
  return "the amounts must be in the bonus's money type and currency";
}

BonusState stateOf(const BalanceView& v, const CasinoWallet& wallet) noexcept
{
  if (v.status(wallet.live()) != AccountStatus::Open)
  {
    return v.status(wallet.allowance()) == AccountStatus::Open ? BonusState::Completed : BonusState::Cancelled;
  }
  return v.balance(wallet.live()) == 1 ? BonusState::Active : BonusState::NotActive;
}

} // namespace ledger::templates::casino
