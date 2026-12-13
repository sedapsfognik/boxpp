#include "ledger/templates/Accounts.hpp"

#include "AccountValidator.hpp"
#include "ledger/core/Errors.hpp"

#include <string>

namespace ledger::templates
{

namespace
{

// The owner of a player's accounts: the player's id (a PlayerId is an OwnerId above 0).
OwnerId ownerOf(const PlayerId& playerId) noexcept
{
  return certain(OwnerId::create(playerId.value()), "a player as an owner");
}

// The owner of the house's, the counterparties' and the pools' accounts.
OwnerId noOwner() noexcept
{
  return certain(OwnerId::create(0), "owner 0");
}

// An account ref from the text of a typed id that fits it (a RefId, a uuid, a provider's name, a
// country, a shard: none longer than an AccountRef); empty for a type that takes no ref.
AccountRef refOf(const std::string& text) noexcept
{
  return certain(AccountRef::create(text), "an account ref");
}

Account ownedByPlayer(const AccountType type, const PlayerId& playerId, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept
{
  return account(type, ownerOf(playerId), moneyConfig, refOf(ref));
}

Account ownedByNoPlayer(const AccountType type, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept
{
  return account(type, noOwner(), moneyConfig, refOf(ref));
}

} // namespace

Account account(const AccountType type, const OwnerId& ownerId, const MoneyConfig& moneyConfig, const AccountRef& ref) noexcept
{
  return certain(AccountValidator::create({
                   .money_type_id = moneyConfig.money_type_id(),
                   .currency_id   = moneyConfig.currency_id(),
                   .type_id       = type,
                   .owner_id      = ownerId,
                   .ref           = ref,
                 }),
                 "an account");
}

Account playerAvailableAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerAvailable, playerId, moneyConfig);
}

Account playerInWaitlistAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& waitlistEntryId) noexcept
{
  return ownedByPlayer(AccountType::PlayerInWaitlist, playerId, moneyConfig, waitlistEntryId.value());
}

Account playerInPlayAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& tableId) noexcept
{
  return ownedByPlayer(AccountType::PlayerInPlay, playerId, moneyConfig, tableId.value());
}

Account playerPendingWithdrawalAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerPendingWithdrawal, playerId, moneyConfig);
}

Account playerWithheldAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept
{
  return ownedByPlayer(AccountType::PlayerWithheld, playerId, moneyConfig, transactionId.value());
}

Account playerDepositHoldAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept
{
  return ownedByPlayer(AccountType::PlayerDepositHold, playerId, moneyConfig, transactionId.value());
}

Account playerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& depositId) noexcept
{
  return ownedByPlayer(AccountType::PlayerBonusDeposit, playerId, moneyConfig, depositId.value());
}

Account playerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::PlayerBonusDeposit, playerId, moneyConfig, bonusId.value());
}

Account playerDebtAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerDebt, playerId, moneyConfig);
}

Account playerBonusWinningsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::PlayerBonusWinnings, playerId, moneyConfig, bonusId.value());
}

Account bonusAllowanceAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::BonusAllowance, playerId, moneyConfig, bonusId.value());
}

Account bonusControlSourceAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::BonusControlSource, moneyConfig);
}

Account bonusLiveSlotAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::BonusLiveSlot, playerId, moneyConfig);
}

Account bonusLiveAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::BonusLive, playerId, moneyConfig, bonusId.value());
}

Account playerRakePointsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerRakePoints, playerId, moneyConfig);
}

Account houseRakePointsIssuerAccount(const MoneyConfig& moneyConfig, const std::uint32_t shard) noexcept
{
  return ownedByNoPlayer(AccountType::HouseRakePointsIssuer, moneyConfig, std::to_string(shard));
}

Account tournamentPoolAccount(const RefId& tournamentId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::TournamentPool, moneyConfig, tournamentId.value());
}

Account tournamentChipIssuerAccount(const RefId& tournamentId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::TournamentChipIssuer, moneyConfig, tournamentId.value());
}

Account houseRakeAccount(const MoneyConfig& moneyConfig, const std::uint32_t shard) noexcept
{
  return ownedByNoPlayer(AccountType::HouseRake, moneyConfig, std::to_string(shard));
}

Account houseFeeIncomeAccount(const MoneyConfig& moneyConfig, const std::uint32_t shard) noexcept
{
  return ownedByNoPlayer(AccountType::HouseFeeIncome, moneyConfig, std::to_string(shard));
}

Account houseConfiscationAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseConfiscation, moneyConfig);
}

Account houseBonusForfeitAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBonusForfeit, moneyConfig);
}

Account houseBonusExpenseAccount(const MoneyConfig& moneyConfig, const RefId& campaignId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBonusExpense, moneyConfig, campaignId.value());
}

Account houseRakebackExpenseAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseRakebackExpense, moneyConfig);
}

Account housePayrollExpenseAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HousePayrollExpense, moneyConfig);
}

Account houseCompensationExpenseAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseCompensationExpense, moneyConfig);
}

Account houseOverlayExpenseAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseOverlayExpense, moneyConfig);
}

Account housePspFeeExpenseAccount(const MoneyConfig& moneyConfig, const PaymentProvider provider) noexcept
{
  return ownedByNoPlayer(AccountType::HousePspFeeExpense, moneyConfig, ledger_api::toStringStd(provider));
}

Account houseBadDebtExpenseAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBadDebtExpense, moneyConfig);
}

Account houseManagedFloatAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseManagedFloat, moneyConfig);
}

Account providerClearingAccount(const PaymentProvider provider, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::ProviderClearing, moneyConfig, ledger_api::toStringStd(provider));
}

Account casinoAggregatorClearingAccount(const RefId& aggregatorId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::CasinoAggregatorClearing, moneyConfig, aggregatorId.value());
}

Account taxPayableAccount(const CountryCode& country, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::TaxPayable, moneyConfig, country.value());
}

Account houseFxPositionAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseFxPosition, moneyConfig);
}

Account houseManualAdjustmentAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseManualAdjustment, moneyConfig);
}

Account houseOpeningBalanceAccount(const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::HouseOpeningBalance, moneyConfig);
}

std::uint32_t shardOf(const RefId& id, const std::uint32_t shards) noexcept
{
  if (shards <= 1)
  {
    return 0;
  }
  std::uint64_t hash = 1469598103934665603ULL;
  for (const std::uint8_t c : id.value())
  {
    hash ^= c;
    hash *= 1099511628211ULL;
  }
  return static_cast<std::uint32_t>(hash % shards); // below `shards`, a std::uint32_t
}

} // namespace ledger::templates
