#pragma once

// The standard chart of ledger accounts (proposal §5) and the template registry (§4).
// This is data for the generic engine; ids are stable and seeded into the DB (V1.002).

#include "ledger/core/catalog.h"

#include <memory>
#include <string>

namespace ledger::chart
{

namespace owner
{
inline constexpr OwnerKindId Player   = 1;
inline constexpr OwnerKindId House    = 2;
inline constexpr OwnerKindId External = 3; // counterparties: payment providers, aggregators, tax authorities
inline constexpr OwnerKindId Pool     = 4; // money held for a group of players (tournament prize pool)
} // namespace owner

namespace ref
{
inline constexpr RefKindId GameSession  = 1; // poker: the table
inline constexpr RefKindId QueueEntry   = 2; // waitlist entry
inline constexpr RefKindId Competition  = 3; // tournament, leaderboard race
inline constexpr RefKindId Counterparty = 4; // payment provider, casino aggregator
inline constexpr RefKindId Campaign     = 5;
inline constexpr RefKindId Bonus        = 6;
inline constexpr RefKindId Shard        = 7;
inline constexpr RefKindId Transaction  = 8; // payment transaction uuid
inline constexpr RefKindId Country      = 9;
} // namespace ref

namespace link
{
inline constexpr LinkKindId PaymentTransaction      = 1; // transaction uuid
inline constexpr LinkKindId PaymentTransactionState = 2; // state row id
inline constexpr LinkKindId GameSession             = 3;
inline constexpr LinkKindId GameRound               = 4; // poker hand, casino round
inline constexpr LinkKindId Competition             = 5;
inline constexpr LinkKindId AggregatorTx            = 6;
inline constexpr LinkKindId ProviderTx              = 7;
inline constexpr LinkKindId Bonus                   = 8;
inline constexpr LinkKindId RestoreRun              = 9;
inline constexpr LinkKindId Campaign                = 10;
} // namespace link

namespace acct
{
// Player money
inline constexpr AccountTypeId PlayerAvailable         = 1;
inline constexpr AccountTypeId PlayerInWaitlist        = 2;
inline constexpr AccountTypeId PlayerInPlay            = 3;
inline constexpr AccountTypeId PlayerPendingWithdrawal = 4;
inline constexpr AccountTypeId PlayerWithheld          = 5;
inline constexpr AccountTypeId PlayerDepositHold       = 6;
inline constexpr AccountTypeId PlayerBonusLocked       = 7;
inline constexpr AccountTypeId PlayerRestricted        = 8;
inline constexpr AccountTypeId PlayerReceivable        = 9;
inline constexpr AccountTypeId PlayerBonusWinnings     = 10;
// Wagering progress (non-cash unit)
inline constexpr AccountTypeId BonusWagerRequired = 20;
inline constexpr AccountTypeId BonusWagered       = 21;
inline constexpr AccountTypeId BonusWagerSource   = 22;
// Casino bonus wallet v2 control (non-cash units)
inline constexpr AccountTypeId BonusAllowance     = 23;
inline constexpr AccountTypeId BonusControlSource = 24;
inline constexpr AccountTypeId BonusLiveSlot      = 25;
inline constexpr AccountTypeId BonusLive          = 26;
// Rake attribution (non-cash unit RAKE_POINTS: millionths of a minor unit)
inline constexpr AccountTypeId PlayerRakePoints = 27;
inline constexpr AccountTypeId RakePointsIssuer = 28;
// Pools
inline constexpr AccountTypeId TournamentPool       = 30;
inline constexpr AccountTypeId TournamentChipIssuer = 31;
// House income
inline constexpr AccountTypeId HouseRake         = 40;
inline constexpr AccountTypeId HouseFeeIncome    = 41;
inline constexpr AccountTypeId HouseConfiscation = 42;
inline constexpr AccountTypeId HouseBonusForfeit = 43;
// House expenses
inline constexpr AccountTypeId HouseBonusExpense        = 50;
inline constexpr AccountTypeId HouseRakebackExpense     = 51;
inline constexpr AccountTypeId HousePayrollExpense      = 52;
inline constexpr AccountTypeId HouseCompensationExpense = 53;
inline constexpr AccountTypeId HouseOverlayExpense      = 54;
inline constexpr AccountTypeId HousePspFeeExpense       = 55;
inline constexpr AccountTypeId HouseBadDebtExpense      = 56;
inline constexpr AccountTypeId HouseManagedFloat        = 57;
// External and technical
inline constexpr AccountTypeId ProviderClearing         = 70;
inline constexpr AccountTypeId CasinoAggregatorClearing = 71;
inline constexpr AccountTypeId TaxPayable               = 72;
inline constexpr AccountTypeId FxPosition               = 73;
inline constexpr AccountTypeId ManualAdjustment         = 74;
inline constexpr AccountTypeId MigrationOpening         = 75;
} // namespace acct

namespace tpl
{
inline constexpr TemplateId DepositApprove     = 1;
inline constexpr TemplateId DepositHold        = 2;
inline constexpr TemplateId DepositHoldRelease = 3;
inline constexpr TemplateId DepositHoldRefund  = 4;
inline constexpr TemplateId WithdrawalRequest  = 5;
inline constexpr TemplateId WithdrawalPaid     = 6;
inline constexpr TemplateId WithdrawalReturn   = 7;
inline constexpr TemplateId WithdrawalWithhold = 8;
inline constexpr TemplateId Confiscation       = 9;
inline constexpr TemplateId Chargeback         = 10;
inline constexpr TemplateId DebtWriteOff       = 11;

inline constexpr TemplateId WaitlistReserve    = 20;
inline constexpr TemplateId WaitlistReturn     = 21;
inline constexpr TemplateId BuyIn              = 22;
inline constexpr TemplateId HandSettlement     = 23;
inline constexpr TemplateId Cashout            = 24;
inline constexpr TemplateId MaintenanceRestore = 25;
inline constexpr TemplateId Rakeback           = 26;
inline constexpr TemplateId HandSettlementNet  = 27;

inline constexpr TemplateId TournamentRegister   = 30;
inline constexpr TemplateId TournamentUnregister = 31;
inline constexpr TemplateId TournamentOverlay    = 32;
inline constexpr TemplateId TournamentPrize      = 33;
inline constexpr TemplateId TournamentBuyIn      = 34;
inline constexpr TemplateId TournamentChips      = 35;
inline constexpr TemplateId TournamentClose      = 36;

inline constexpr TemplateId CasinoBonusActivate = 40;
inline constexpr TemplateId CasinoBet           = 41;
inline constexpr TemplateId CasinoWin           = 42;
inline constexpr TemplateId CasinoBonusEnd      = 43;
inline constexpr TemplateId CasinoRollback      = 44;
// Casino bonus wallet v2 (the bonus money lives in the casino; the ledger holds the player's real
// money the bonus restricts, and the bonus's cash-out allowance)
inline constexpr TemplateId CasinoDepositReserve = 45;
inline constexpr TemplateId CasinoDepositRelease = 46;
inline constexpr TemplateId CasinoWalletActivate = 47;
inline constexpr TemplateId CasinoWalletHold     = 48;
inline constexpr TemplateId CasinoWalletSettle   = 49;

inline constexpr TemplateId PromoCredit  = 50;
inline constexpr TemplateId Compensation = 51;
inline constexpr TemplateId Payroll      = 52;
inline constexpr TemplateId P2PTransfer  = 53;
inline constexpr TemplateId ManagedFloat = 54;

inline constexpr TemplateId ManualAdjustment = 60;
inline constexpr TemplateId OpeningBalance   = 61;
inline constexpr TemplateId FxConversion     = 62;

TemplateRef v1(TemplateId id); // version 1 of a template
} // namespace tpl

// Money type of the wagering-progress unit. Must not collide with the platform's money types.
inline constexpr MoneyType kWagerMoneyType = 1000;
// Money type of a casino bonus's cash-out allowance (wallet v2), per currency.
inline constexpr MoneyType kAllowanceMoneyType = 1001;
// Money type of the live-bonus slot (wallet v2): one per player, across currencies (currency 0).
inline constexpr MoneyType kSlotMoneyType = 1002;
// Rake attribution (participation rake): not money. Rake raked in unit {m, c} is attributed in
// unit {kRakePointsBase + m, c}, kRakePointsPerMinor points per minor unit (1101 = real-money
// rake). Bonuses read the points and pay money rounded once. Invariant I11 keeps the points issued
// equal to house_rake x kRakePointsPerMinor.
inline constexpr MoneyType kRakePointsBase  = 1100;
inline constexpr Amount kRakePointsPerMinor = 1'000'000;
inline Unit rakePointsUnit(const Unit& rake)
{
  return Unit{ static_cast<MoneyType>(kRakePointsBase + rake.moneyType), rake.currency };
}

std::shared_ptr<Catalog> standardCatalog();

// The seed migration (db/ledger/migrations/…_standard_chart.sql) generated from the catalog; a
// test keeps the file in sync.
std::string seedSql(const Catalog& catalog);

// The service's protocol enums of the chart (protocol/spec/enums/AccountType.yaml and
// JournalTemplate.yaml), generated from the catalog so the API's numbers are the chart's ids; a
// test keeps the files in sync. Codes become PascalCase names: player_available → PlayerAvailable.
std::string accountTypeEnumYaml(const Catalog& catalog);
std::string journalTemplateEnumYaml(const Catalog& catalog);

// Key helpers.
AccountKey playerKey(AccountTypeId type, OwnerId player, Unit unit, std::string ref = {});
AccountKey houseKey(AccountTypeId type, Unit unit, std::string ref = {}); // house, external and pool types (owner 0)

} // namespace ledger::chart
