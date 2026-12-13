#pragma once

// Every ledger account a template names, one builder per AccountType (protocol/spec/enums/AccountType.yaml),
// named after the type: `playerAvailableAccount(playerId, moneyConfig)`. A template names its accounts
// only through these. Each takes the parts that identify the account, already typed (a PlayerId, a
// RefId, a PaymentProvider, a uuid), so the account is always valid and the builder returns it, never
// a Result. The owner is the player for a player's account and 0 for the others (OwnerType.yaml);
// the ref is what the type's RefType names, written by the builder (chart.cpp describes each type).
//
// Argument order: a player's account takes the player, the money config, then its ref; an external
// or pool account takes the counterparty or tournament it belongs to, then the money config; a house
// account takes the money config, then its ref. `moneyConfig` is the account's own money type and
// currency: for a counter (an allowance, a live-bonus slot, rake points, tournament chips) it is the
// counter's money config, not the money it counts.

#include "generated/cpp/enums/PaymentProvider.hpp"
#include "generated/cpp/types/AccountRef.hpp"
#include "generated/cpp/types/CountryCode.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/RefId.hpp"
#include "ledger/core/Types.hpp"

#include <cstdint>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::templates
{

using ledger_api::AccountRef;
using ledger_api::CountryCode;
using ledger_api::PaymentProvider;
using ledger_api::PlayerId;
using ledger_api::RefId;

// Any account, by what identifies it: for the engine and the tests. Templates use the builders below.
// The catalog checks the shape (an owner where the owner type has ids, a ref where the type takes one)
// when the journal entry is posted.
Account account(AccountType type, const OwnerId& ownerId, const MoneyConfig& moneyConfig, const AccountRef& ref) noexcept;

// --- Player money (owner: the player) ------------------------------------------------------------

// PlayerAvailable: spendable and withdrawable money. No ref.
Account playerAvailableAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// PlayerInWaitlist: a buy-in reserved while the player waits for a seat. Ref: the waitlist entry.
Account playerInWaitlistAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& waitlistEntryId) noexcept;
// PlayerInPlay: money brought into a game session. Ref: the game session (a table, a tournament session).
Account playerInPlayAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& tableId) noexcept;
// PlayerPendingWithdrawal: money the player asked to withdraw, not yet paid out. No ref.
Account playerPendingWithdrawalAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// PlayerWithheld: a withdrawal PRM declined. Ref: the withdrawal's payment transaction.
Account playerWithheldAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept;
// PlayerDepositHold: a deposit held for PRM review. Ref: the deposit's payment transaction.
Account playerDepositHoldAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept;
// PlayerBonusDeposit: the qualifying deposit a casino bonus locks. Ref: the deposit's uuid until the
// bonus activates (a reservation), then the bonus.
Account playerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const boxpp::Uuid& depositId) noexcept;
Account playerBonusDepositAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept;
// PlayerDebt: what the player owes (negative = owed). No ref.
Account playerDebtAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// PlayerBonusWinnings: real winnings a live casino bonus holds. Ref: the bonus.
Account playerBonusWinningsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept;

// --- Casino bonus counters and rake points (not money) -------------------------------------------

// BonusAllowance (owner: the player): what a bonus may still pay into real money; moneyConfig is the
// Allowance money type in the bonus's currency. Ref: the bonus.
Account bonusAllowanceAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept;
// BonusControlSource (owner: the house): the counterpart of allowances and live-bonus slots, one per
// money config (Allowance or BonusSlot). No ref.
Account bonusControlSourceAccount(const MoneyConfig& moneyConfig) noexcept;
// BonusLiveSlot (owner: the player): 1 while the player has a live bonus in the currency; moneyConfig
// is the BonusSlot money type. No ref.
Account bonusLiveSlotAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// BonusLive (owner: the player): 1 while this bonus is live; moneyConfig is the BonusSlot money type.
// Ref: the bonus.
Account bonusLiveAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept;
// PlayerRakePoints (owner: the player): the player's participation rake in points; moneyConfig is the
// rake points money config (chart.h). No ref.
Account playerRakePointsAccount(const PlayerId& playerId, const MoneyConfig& moneyConfig) noexcept;
// HouseRakePointsIssuer (owner: the house): the counterpart of rake points; moneyConfig is the rake
// points money config. Ref: the shard (shardOf).
Account houseRakePointsIssuerAccount(const MoneyConfig& moneyConfig, std::uint32_t shard) noexcept;

// --- Tournaments (owner: the pool) ---------------------------------------------------------------

// TournamentPool: the prize pool owed to the participants. Ref: the tournament (competition).
Account tournamentPoolAccount(const RefId& tournamentId, const MoneyConfig& moneyConfig) noexcept;
// TournamentChipIssuer: issues the tournament's chips; moneyConfig is the chips' money config. Ref:
// the tournament (competition).
Account tournamentChipIssuerAccount(const RefId& tournamentId, const MoneyConfig& moneyConfig) noexcept;

// --- House income (owner: the house) -------------------------------------------------------------

// HouseRake: rake from player-vs-player games. Ref: the shard (shardOf).
Account houseRakeAccount(const MoneyConfig& moneyConfig, std::uint32_t shard) noexcept;
// HouseFeeIncome: fees the house keeps other than rake. Ref: the shard, 0 unless the caller spreads it.
Account houseFeeIncomeAccount(const MoneyConfig& moneyConfig, std::uint32_t shard = 0) noexcept;
// HouseConfiscation: money taken from players for good. No ref.
Account houseConfiscationAccount(const MoneyConfig& moneyConfig) noexcept;
// HouseBonusForfeit: bonus money players lose. No ref.
Account houseBonusForfeitAccount(const MoneyConfig& moneyConfig) noexcept;

// --- House expenses (owner: the house) -----------------------------------------------------------

// HouseBonusExpense: every promotional credit. Ref: the campaign.
Account houseBonusExpenseAccount(const MoneyConfig& moneyConfig, const RefId& campaignId) noexcept;
// HouseRakebackExpense: rakeback returned to players. No ref.
Account houseRakebackExpenseAccount(const MoneyConfig& moneyConfig) noexcept;
// HousePayrollExpense: money paid to people for work. No ref.
Account housePayrollExpenseAccount(const MoneyConfig& moneyConfig) noexcept;
// HouseCompensationExpense: making good a problem the house caused. No ref.
Account houseCompensationExpenseAccount(const MoneyConfig& moneyConfig) noexcept;
// HouseOverlayExpense: topping up a guaranteed tournament prize pool. No ref.
Account houseOverlayExpenseAccount(const MoneyConfig& moneyConfig) noexcept;
// HousePspFeeExpense: payment-provider fees the house absorbs. Ref: the provider (counterparty), by name.
Account housePspFeeExpenseAccount(const MoneyConfig& moneyConfig, PaymentProvider provider) noexcept;
// HouseBadDebtExpense: player debt the house writes off. No ref.
Account houseBadDebtExpenseAccount(const MoneyConfig& moneyConfig) noexcept;
// HouseManagedFloat: source and sink of money for house-managed players. No ref.
Account houseManagedFloatAccount(const MoneyConfig& moneyConfig) noexcept;

// --- Counterparties (owner: external) ------------------------------------------------------------

// ProviderClearing: money in transit with a payment provider. Ref: the provider (counterparty), by name.
Account providerClearingAccount(PaymentProvider provider, const MoneyConfig& moneyConfig) noexcept;
// CasinoAggregatorClearing: money in transit with a casino aggregator. Ref: the aggregator (counterparty).
Account casinoAggregatorClearingAccount(const RefId& aggregatorId, const MoneyConfig& moneyConfig) noexcept;
// TaxPayable: tax withheld from players, owed to a tax authority. Ref: the country.
Account taxPayableAccount(const CountryCode& country, const MoneyConfig& moneyConfig) noexcept;

// --- House operations (owner: the house) ---------------------------------------------------------

// HouseFxPosition: open currency exposure from conversions, one per money config. No ref.
Account houseFxPositionAccount(const MoneyConfig& moneyConfig) noexcept;
// HouseManualAdjustment: the counterpart of staff balance edits. No ref.
Account houseManualAdjustmentAccount(const MoneyConfig& moneyConfig) noexcept;
// HouseOpeningBalance: the counterpart of balances from outside the ledger's history. No ref.
Account houseOpeningBalanceAccount(const MoneyConfig& moneyConfig) noexcept;

// The shard of a busy house account (HouseRake, HouseRakePointsIssuer) that `id` posts to: stable
// (FNV-1a), so the same hand always lands on the same shard; 0 when there is one shard or none.
std::uint32_t shardOf(const RefId& id, std::uint32_t shards) noexcept;

} // namespace ledger::templates
