#include "ledger/operations/Accounts.hpp"

#include "AccountValidator.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/operations/Shards.hpp"
#include "ledger/operations/chart/ShardCount.hpp"

#include <string>

namespace ledger::operations
{

namespace
{

// The owner of a player's accounts: the player's id (a PlayerId is an OwnerId above 0).
OwnerId ownerOf(const PlayerId& playerId) noexcept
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
AccountRef refOf(const std::string& text) noexcept
{
  return expectValid(AccountRef::create(text), "an account ref");
}

Account ownedByPlayer(const AccountType type, const PlayerId& playerId, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept
{
  return account(type, ownerOf(playerId), moneyConfig, refOf(ref));
}

// The ref of a house account sharded by `playerId` or `id` (chart::shardCount of `type`): the shard.
std::string shardRef(const AccountType type, const PlayerId& playerId) noexcept
{
  return std::to_string(shardOf(playerId, chart::shardCount(type)));
}

std::string shardRef(const AccountType type, const ExternalRefId& id) noexcept
{
  return std::to_string(shardOf(id, chart::shardCount(type)));
}

Account ownedByNoPlayer(const AccountType type, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept
{
  return account(type, noOwner(), moneyConfig, refOf(ref));
}

} // namespace

Account account(const AccountType type, const OwnerId& ownerId, const MoneyConfig& moneyConfig, const AccountRef& ref) noexcept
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

Account playerAvailableAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerAvailable, playerId, moneyConfig);
}

Account playerInWaitlistAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& waitlistEntryId) noexcept
{
  return ownedByPlayer(AccountType::PlayerInWaitlist, playerId, moneyConfig, waitlistEntryId.value());
}

Account playerInPlayAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& tableId) noexcept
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

Account playerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::PlayerBonusDeposit, playerId, moneyConfig, bonusId.value());
}

Account playerDebtAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerDebt, playerId, moneyConfig);
}

Account playerBonusWinningsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::PlayerBonusWinnings, playerId, moneyConfig, bonusId.value());
}

Account bonusAllowanceAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::BonusAllowance, playerId, moneyConfig, bonusId.value());
}

Account bonusControlSourceAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::BonusControlSource, moneyConfig, shardRef(AccountType::BonusControlSource, playerId));
}

Account bonusLiveSlotAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::BonusLiveSlot, playerId, moneyConfig);
}

Account bonusLiveAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept
{
  return ownedByPlayer(AccountType::BonusLive, playerId, moneyConfig, bonusId.value());
}

Account playerRakePointsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByPlayer(AccountType::PlayerRakePoints, playerId, moneyConfig);
}

Account houseRakePointsIssuerAccount(const MoneyConfig& moneyConfig, const ExternalRefId& handId) noexcept
{
  // The rake's count, so a hand's rake and its points share a shard (chart::shardCount keeps the two equal).
  return ownedByNoPlayer(AccountType::HouseRakePointsIssuer, moneyConfig, std::to_string(shardOf(handId, chart::shardCount(AccountType::HouseRake))));
}

Account tournamentPoolAccount(const ExternalRefId& tournamentId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::TournamentPool, moneyConfig, tournamentId.value());
}

Account tournamentChipIssuerAccount(const ExternalRefId& tournamentId, const MoneyConfig& moneyConfig) noexcept
{
  return ownedByNoPlayer(AccountType::TournamentChipIssuer, moneyConfig, tournamentId.value());
}

Account houseRakeAccount(const MoneyConfig& moneyConfig, const ExternalRefId& handId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseRake, moneyConfig, std::to_string(shardOf(handId, chart::shardCount(AccountType::HouseRake))));
}

Account houseFeeIncomeAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseFeeIncome, moneyConfig, shardRef(AccountType::HouseFeeIncome, playerId));
}

Account houseFeeIncomeAccount(const MoneyConfig& moneyConfig, const ExternalRefId& tournamentId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseFeeIncome, moneyConfig, shardRef(AccountType::HouseFeeIncome, tournamentId));
}

Account houseConfiscationAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseConfiscation, moneyConfig, shardRef(AccountType::HouseConfiscation, playerId));
}

Account houseBonusForfeitAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBonusForfeit, moneyConfig, shardRef(AccountType::HouseBonusForfeit, playerId));
}

Account houseBonusExpenseAccount(const MoneyConfig& moneyConfig, const ExternalRefId& campaignId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBonusExpense, moneyConfig, campaignId.value());
}

Account houseRakebackExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseRakebackExpense, moneyConfig, shardRef(AccountType::HouseRakebackExpense, playerId));
}

Account housePayrollExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HousePayrollExpense, moneyConfig, shardRef(AccountType::HousePayrollExpense, playerId));
}

Account houseCompensationExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseCompensationExpense, moneyConfig, shardRef(AccountType::HouseCompensationExpense, playerId));
}

Account houseOverlayExpenseAccount(const MoneyConfig& moneyConfig, const ExternalRefId& tournamentId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseOverlayExpense, moneyConfig, shardRef(AccountType::HouseOverlayExpense, tournamentId));
}

Account housePspFeeExpenseAccount(const MoneyConfig& moneyConfig, const PaymentProvider provider, const boxpp::Uuid& transactionId) noexcept
{
  // The transaction's shard, as its psp_clearing: a provider's name (at most 22) and a shard fit an AccountRef.
  const std::uint32_t shard = shardOf(transactionId, chart::shardCount(AccountType::HousePspFeeExpense));
  return ownedByNoPlayer(AccountType::HousePspFeeExpense, moneyConfig, ledger_api::toStringStd(provider) + ":" + std::to_string(shard));
}

Account houseBadDebtExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseBadDebtExpense, moneyConfig, shardRef(AccountType::HouseBadDebtExpense, playerId));
}

Account houseManagedFloatAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseManagedFloat, moneyConfig, shardRef(AccountType::HouseManagedFloat, playerId));
}

Account pspClearingAccount(const PaymentProvider provider, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept
{
  // A provider's name is at most 22 characters and a shard below chart::shardCount (64): the ref
  // fits an AccountRef (CoreTest, Chart.ShardCountsFitTheirAccounts).
  const std::uint32_t shard = shardOf(transactionId, chart::shardCount(AccountType::PspClearing));
  return ownedByNoPlayer(AccountType::PspClearing, moneyConfig, ledger_api::toStringStd(provider) + ":" + std::to_string(shard));
}

Account casinoAggregatorClearingAccount(const AggregatorId& aggregatorId, const MoneyConfig& moneyConfig, const ExternalRefId& roundId) noexcept
{
  // An AggregatorId is at most 61 characters and a shard below chart::shardCount (64): the ref fits an
  // AccountRef (CoreTest, Chart.ShardCountsFitTheirAccounts, checks the count leaves room).
  const std::uint32_t shard = shardOf(roundId, chart::shardCount(AccountType::CasinoAggregatorClearing));
  return ownedByNoPlayer(AccountType::CasinoAggregatorClearing, moneyConfig, aggregatorId.value() + ":" + std::to_string(shard));
}

Account taxPayableAccount(const CountryCode& country, const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  // A country code and a shard fit an AccountRef.
  return ownedByNoPlayer(AccountType::TaxPayable, moneyConfig, country.value() + ":" + shardRef(AccountType::TaxPayable, playerId));
}

Account houseFxPositionAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseFxPosition, moneyConfig, shardRef(AccountType::HouseFxPosition, playerId));
}

Account houseManualAdjustmentAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseManualAdjustment, moneyConfig, shardRef(AccountType::HouseManualAdjustment, playerId));
}

Account houseOpeningBalanceAccount(const MoneyConfig& moneyConfig, const OwnerId& ownerId) noexcept
{
  return ownedByNoPlayer(AccountType::HouseOpeningBalance, moneyConfig, std::to_string(shardOf(ownerId, chart::shardCount(AccountType::HouseOpeningBalance))));
}

} // namespace ledger::operations
