#include "logic/operations/Accounts.hpp"

#include "AccountValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/operations/Shards.hpp"
#include "logic/operations/chart/ShardCount.hpp"

#include <string>

namespace ledger::operations
{

namespace
{

// The owner of a player's accounts: the player's id (a PlayerId is an OwnerId above 0).
OwnerId getOwner(const PlayerId& playerId) noexcept
{
  return expectValid(OwnerId::create(playerId.value()), "a player as an owner");
}

// The owner of the house's, the counterparties' and the pools' accounts.
OwnerId noOwner() noexcept
{
  return expectValid(OwnerId::create(0), "owner 0");
}

// An account ref from the text of a typed id that fits it (a ExternalRefId, a uuid, a provider's name, a
// country, a shard: none longer than an AccountRef); empty for a type that takes no ref.
AccountRef getRef(const std::string& text) noexcept
{
  return expectValid(AccountRef::create(text), "an account ref");
}

Account ownedByPlayer(const AccountType type, const PlayerId& playerId, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept
{
  return getAccount(type, getOwner(playerId), moneyConfig, getRef(ref));
}

// The ref of a house account sharded by `playerId` or `id` (chart::getShardCount of `type`): the shard.
std::string getShardRef(const AccountType type, const PlayerId& playerId) noexcept
{
  return std::to_string(getShard(playerId, chart::getShardCount(type)));
}

std::string getShardRef(const AccountType type, const ExternalRefId& id) noexcept
{
  return std::to_string(getShard(id, chart::getShardCount(type)));
}

Account ownedByNoPlayer(const AccountType type, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept
{
  return getAccount(type, noOwner(), moneyConfig, getRef(ref));
}

} // namespace

Account getAccount(const AccountType type, const OwnerId& ownerId, const MoneyConfig& moneyConfig, const AccountRef& ref) noexcept
{
  return expectValid(AccountValidator::create({
                       .money_type_id = moneyConfig.money_type_id(),
                       .currency_id   = moneyConfig.currency_id(),
                       .type_id       = type,
                       .owner_id      = ownerId,
                       .ref           = ref,
                     }),
                     "an account");
}

Account getPlayerAvailableAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerAvailable, playerId, moneyConfig);
}

Account getPlayerInWaitlistAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& waitlistEntryId) noexcept
{
  return ownedByPlayer(AccountType::PlayerInWaitlist, playerId, moneyConfig, waitlistEntryId.value());
}

Account getPlayerInPlayAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& tableId) noexcept
{
  return ownedByPlayer(AccountType::PlayerInPlay, playerId, moneyConfig, tableId.value());
}

Account getPlayerPendingWithdrawalAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerPendingWithdrawal, playerId, moneyConfig);
}

Account getPlayerWithheldAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept
{
  return ownedByPlayer(AccountType::PlayerWithheld, playerId, moneyConfig, transactionId.value());
}

Account getPlayerDepositHoldAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept
{
  return ownedByPlayer(AccountType::PlayerDepositHold, playerId, moneyConfig, transactionId.value());
}

Account getPlayerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& depositId) noexcept
{
  return ownedByPlayer(AccountType::PlayerBonusDeposit, playerId, moneyConfig, depositId.value());
}

Account getPlayerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::PlayerBonusDeposit, playerId, moneyConfig, bonusId.value());
}

Account getPlayerDebtAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerDebt, playerId, moneyConfig);
}

Account getPlayerBonusWinningsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::PlayerBonusWinnings, playerId, moneyConfig, bonusId.value());
}

Account getBonusAllowanceAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::BonusAllowance, playerId, moneyConfig, bonusId.value());
}

Account getBonusControlSourceAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::BonusControlSource, moneyConfig, getShardRef(AccountType::BonusControlSource, playerId));
}

Account getBonusLiveSlotAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::BonusLiveSlot, playerId, moneyConfig);
}

Account getBonusLiveAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::BonusLive, playerId, moneyConfig, bonusId.value());
}

Account getPlayerRakePointsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerRakePoints, playerId, moneyConfig);
}

Account getHouseRakePointsIssuerAccount(const MoneyConfig& moneyConfig, const ExternalRefId& handId) noexcept
{
  // The rake's count, so a hand's rake and its points share a shard (chart::getShardCount keeps the two equal).
  return ownedByNoPlayer(AccountType::HouseRakePointsIssuer, moneyConfig, std::to_string(getShard(handId, chart::getShardCount(AccountType::HouseRake))));
}

Account getTournamentPoolAccount(const ExternalRefId& tournamentId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::TournamentPool, moneyConfig, tournamentId.value());
}

Account getTournamentChipIssuerAccount(const ExternalRefId& tournamentId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::TournamentChipIssuer, moneyConfig, tournamentId.value());
}

Account getHouseRakeAccount(const MoneyConfig& moneyConfig, const ExternalRefId& handId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseRake, moneyConfig, std::to_string(getShard(handId, chart::getShardCount(AccountType::HouseRake))));
}

Account getHouseFeeIncomeAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseFeeIncome, moneyConfig, getShardRef(AccountType::HouseFeeIncome, playerId));
}

Account getHouseFeeIncomeAccount(const MoneyConfig& moneyConfig, const ExternalRefId& tournamentId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseFeeIncome, moneyConfig, getShardRef(AccountType::HouseFeeIncome, tournamentId));
}

Account getHouseConfiscationAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseConfiscation, moneyConfig, getShardRef(AccountType::HouseConfiscation, playerId));
}

Account getHouseBonusForfeitAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBonusForfeit, moneyConfig, getShardRef(AccountType::HouseBonusForfeit, playerId));
}

Account getHouseBonusExpenseAccount(const MoneyConfig& moneyConfig, const ExternalRefId& campaignId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBonusExpense, moneyConfig, campaignId.value());
}

Account getHouseRakebackExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseRakebackExpense, moneyConfig, getShardRef(AccountType::HouseRakebackExpense, playerId));
}

Account getHousePayrollExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HousePayrollExpense, moneyConfig, getShardRef(AccountType::HousePayrollExpense, playerId));
}

Account getHouseCompensationExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseCompensationExpense, moneyConfig, getShardRef(AccountType::HouseCompensationExpense, playerId));
}

Account getHouseOverlayExpenseAccount(const MoneyConfig& moneyConfig, const ExternalRefId& tournamentId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseOverlayExpense, moneyConfig, getShardRef(AccountType::HouseOverlayExpense, tournamentId));
}

Account getHousePspFeeExpenseAccount(const MoneyConfig& moneyConfig, const PspId provider, const boxpp::Uuid& transactionId) noexcept
{
  // The transaction's shard, as its psp_clearing: a provider's name (at most 22) and a shard fit an AccountRef.
  const std::uint32_t shard = getShard(transactionId, chart::getShardCount(AccountType::HousePspFeeExpense));
  return ownedByNoPlayer(AccountType::HousePspFeeExpense, moneyConfig, ledger_api::toStringStd(provider) + ":" + std::to_string(shard));
}

Account getHouseBadDebtExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBadDebtExpense, moneyConfig, getShardRef(AccountType::HouseBadDebtExpense, playerId));
}

Account getHouseManagedFloatAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseManagedFloat, moneyConfig, getShardRef(AccountType::HouseManagedFloat, playerId));
}

Account getPspClearingAccount(const PspId provider, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept
{
  // A provider's name is at most 22 characters and a shard below chart::getShardCount (64): the ref
  // fits an AccountRef (CoreTest, Chart.ShardCountsFitTheirAccounts).
  const std::uint32_t shard = getShard(transactionId, chart::getShardCount(AccountType::PspClearing));
  return ownedByNoPlayer(AccountType::PspClearing, moneyConfig, ledger_api::toStringStd(provider) + ":" + std::to_string(shard));
}

Account getCasinoAggregatorClearingAccount(const AggregatorId& aggregatorId, const MoneyConfig& moneyConfig, const ExternalRefId& roundId) noexcept
{
  // An AggregatorId is at most 61 characters and a shard below chart::getShardCount (64): the ref fits an
  // AccountRef (CoreTest, Chart.ShardCountsFitTheirAccounts, checks the count leaves room).
  const std::uint32_t shard = getShard(roundId, chart::getShardCount(AccountType::CasinoAggregatorClearing));
  return ownedByNoPlayer(AccountType::CasinoAggregatorClearing, moneyConfig, aggregatorId.value() + ":" + std::to_string(shard));
}

Account getTaxPayableAccount(const CountryCode& country, const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  // A country code and a shard fit an AccountRef.
  return ownedByNoPlayer(AccountType::TaxPayable, moneyConfig, country.value() + ":" + getShardRef(AccountType::TaxPayable, playerId));
}

Account getHouseFxPositionAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseFxPosition, moneyConfig, getShardRef(AccountType::HouseFxPosition, playerId));
}

Account getHouseManualAdjustmentAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseManualAdjustment, moneyConfig, getShardRef(AccountType::HouseManualAdjustment, playerId));
}

Account getHouseOpeningBalanceAccount(const MoneyConfig& moneyConfig, const OwnerId& ownerId) noexcept
{
  return ownedByNoPlayer(
    AccountType::HouseOpeningBalance, moneyConfig, std::to_string(getShard(ownerId, chart::getShardCount(AccountType::HouseOpeningBalance))));
}

} // namespace ledger::operations
