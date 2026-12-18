#pragma once

// Every ledger account an operation names, one builder per AccountType (protocol/spec/enums/AccountType.yaml),
// named after the type: `getPlayerAvailableAccount(playerId, moneyConfig)`. An operation names its accounts
// only through these. Each takes the parts that identify the account, already typed (a PlayerId, a
// ExternalRefId, a PspId, a uuid), so the account is always valid and the builder returns it, never
// a Result. The owner is the player for a player's account and 0 for the others (OwnerType.yaml);
// the ref is what the type's AccountRefType names, written by the builder (chart/StandardCatalog.cpp describes each type).
//
// Argument order: a player's account takes the player, the money config, then its ref; an external
// or pool account takes the counterparty or tournament it belongs to, then the money config; a house
// account takes the money config, then its ref. `moneyConfig` is the account's own money type and
// currency: for a counter (an allowance, a live-bonus slot, rake points, tournament chips) it is the
// counter's money config, not the money it counts.

#include "Account.hpp"
#include "MoneyConfig.hpp"
#include "logic/core/ProtocolTypes.hpp"

#include <cstdint>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::operations
{

// Any account, by what identifies it: for the engine and the tests. Operations use the builders below.
// The catalog checks the shape (an owner where the owner type has ids, a ref where the type takes one)
// when the journal entry is posted.
Account getAccount(AccountType type, const OwnerId& ownerId, const MoneyConfig& moneyConfig, const AccountRef& ref) noexcept;

// --- Player money (owner: the player) ------------------------------------------------------------

// PlayerAvailable: spendable and withdrawable money. No ref.
Account getPlayerAvailableAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// PlayerInWaitlist: a buy-in reserved while the player waits for a seat. Ref: the waitlist entry.
Account getPlayerInWaitlistAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& waitlistEntryId) noexcept;
// PlayerInPlay: money brought into a game session. Ref: the game session (a table, a tournament session).
Account getPlayerInPlayAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& tableId) noexcept;
// PlayerPendingWithdrawal: money the player asked to withdraw, not yet paid out. No ref.
Account getPlayerPendingWithdrawalAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// PlayerWithheld: a withdrawal PRM declined. Ref: the withdrawal's payment transaction.
Account getPlayerWithheldAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept;
// PlayerDepositHold: a deposit held for PRM review. Ref: the deposit's payment transaction.
Account getPlayerDepositHoldAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept;
// PlayerBonusDeposit: the qualifying deposit a casino bonus locks. Ref: the deposit's uuid until the
// bonus activates (a reservation), then the bonus.
Account getPlayerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& depositId) noexcept;
Account getPlayerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept;
// PlayerDebt: what the player owes (negative = owed). No ref.
Account getPlayerDebtAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// PlayerBonusWinnings: real winnings a live casino bonus holds. Ref: the bonus.
Account getPlayerBonusWinningsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept;

// --- Casino bonus counters and rake points (not money) -------------------------------------------

// BonusAllowance (owner: the player): what a bonus may still pay into real money; moneyConfig is the
// Allowance money type in the bonus's currency. Ref: the bonus.
Account getBonusAllowanceAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept;
// BonusControlSource (owner: the house): the counterpart of allowances and live-bonus slots, one per
// money config (Allowance or BonusSlot). Ref: the shard of the player the posting is for.
Account getBonusControlSourceAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
// BonusLiveSlot (owner: the player): 1 while the player has a live bonus in the currency; moneyConfig
// is the BonusSlot money type. No ref.
Account getBonusLiveSlotAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// BonusLive (owner: the player): 1 while this bonus is live; moneyConfig is the BonusSlot money type.
// Ref: the bonus.
Account getBonusLiveAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept;
// PlayerRakePoints (owner: the player): the player's participation rake in points; moneyConfig is the
// rake points money config (chart/RakePoints.hpp). No ref.
Account getPlayerRakePointsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// HouseRakePointsIssuer (owner: the house): the counterpart of rake points; moneyConfig is the rake
// points money config. Ref: the hand's shard (getShard over its id, chart::getShardCount), the same as
// its rake's.
Account getHouseRakePointsIssuerAccount(const MoneyConfig& moneyConfig, const ExternalRefId& handId) noexcept;

// --- Tournaments (owner: the pool) ---------------------------------------------------------------

// TournamentPool: the prize pool owed to the participants. Ref: the tournament (competition).
Account getTournamentPoolAccount(const ExternalRefId& tournamentId, const MoneyConfig& moneyConfig) noexcept;
// TournamentChipIssuer: issues the tournament's chips; moneyConfig is the chips' money config. Ref:
// the tournament (competition).
Account getTournamentChipIssuerAccount(const ExternalRefId& tournamentId, const MoneyConfig& moneyConfig) noexcept;

// --- House income (owner: the house) -------------------------------------------------------------

// HouseRake: rake from player-vs-player games. Ref: the hand's shard (getShard over its id).
Account getHouseRakeAccount(const MoneyConfig& moneyConfig, const ExternalRefId& handId) noexcept;
// HouseFeeIncome: fees the house keeps other than rake. Ref: the shard of the player who paid the
// fee (a withdrawal's, a tournament seat's, its refund's), or of the tournament whose pool's rest it is.
Account getHouseFeeIncomeAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
Account getHouseFeeIncomeAccount(const MoneyConfig& moneyConfig, const ExternalRefId& tournamentId) noexcept;
// HouseConfiscation: money taken from players for good. Ref: the shard of the player the posting is for.
Account getHouseConfiscationAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
// HouseBonusForfeit: bonus money players lose. Ref: the shard of the player the posting is for.
Account getHouseBonusForfeitAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;

// --- House expenses (owner: the house) -----------------------------------------------------------

// HouseBonusExpense: every promotional credit. Ref: the campaign.
Account getHouseBonusExpenseAccount(const MoneyConfig& moneyConfig, const ExternalRefId& campaignId) noexcept;
// HouseRakebackExpense: rakeback returned to players. Ref: the shard of the player the posting is for.
Account getHouseRakebackExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
// HousePayrollExpense: money paid to people for work. Ref: the shard of the player the posting is for.
Account getHousePayrollExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
// HouseCompensationExpense: making good a problem the house caused. Ref: the shard of the player the posting is for.
Account getHouseCompensationExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
// HouseOverlayExpense: topping up a guaranteed tournament prize pool. Ref: the tournament's shard.
Account getHouseOverlayExpenseAccount(const MoneyConfig& moneyConfig, const ExternalRefId& tournamentId) noexcept;
// HousePspFeeExpense: payment-provider fees the house absorbs. Ref: "<provider>:<shard>", the
// payment's transaction's shard, as its psp_clearing.
Account getHousePspFeeExpenseAccount(const MoneyConfig& moneyConfig, PspId provider, const boxpp::Uuid& transactionId) noexcept;
// HouseBadDebtExpense: player debt the house writes off. Ref: the shard of the player the posting is for.
Account getHouseBadDebtExpenseAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
// HouseManagedFloat: source and sink of money for house-managed players. Ref: the shard of the player the posting is for.
Account getHouseManagedFloatAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;

// --- Counterparties (owner: external) ------------------------------------------------------------

// PspClearing: money in transit with a payment provider, one account per shard (chart::getShardCount).
// Ref: "<provider>:<shard>", the shard of the payment's transaction, so everything that happens to
// one transaction meets on one account.
Account getPspClearingAccount(PspId provider, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept;
// CasinoAggregatorClearing: money in transit with a casino aggregator, one account per shard.
// Ref: "<aggregator_id>:<shard>", the shard of the round, so a round's bet, win and rollback meet
// on one account.
Account getCasinoAggregatorClearingAccount(const AggregatorId& aggregatorId, const MoneyConfig& moneyConfig, const ExternalRefId& roundId) noexcept;
// TaxPayable: tax withheld from players, owed to a tax authority. Ref: "<country>:<shard>", the
// shard of the player it was withheld from.
Account getTaxPayableAccount(const CountryCode& country, const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;

// --- House operations (owner: the house) ---------------------------------------------------------

// HouseFxPosition: open currency exposure from conversions, one per money config. Ref: the shard of the player the posting is for.
Account getHouseFxPositionAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
// HouseManualAdjustment: the counterpart of staff balance edits. Ref: the shard of the player the posting is for.
Account getHouseManualAdjustmentAccount(const MoneyConfig& moneyConfig, const PlayerId& playerId) noexcept;
// HouseOpeningBalance: the counterpart of balances from outside the ledger's history. Ref: the shard
// of the opened account's owner.
Account getHouseOpeningBalanceAccount(const MoneyConfig& moneyConfig, const OwnerId& ownerId) noexcept;

} // namespace ledger::operations
