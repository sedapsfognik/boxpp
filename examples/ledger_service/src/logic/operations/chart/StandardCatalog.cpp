#include "logic/operations/chart/StandardCatalog.hpp"

#include "AccountFlowValidator.hpp"
#include "AccountRefTypeDefValidator.hpp"
#include "AccountTypeDefValidator.hpp"
#include "BalanceLinkDefValidator.hpp"
#include "LedgerOperationDefValidator.hpp"
#include "LinkTypeDefValidator.hpp"
#include "OwnerTypeDefValidator.hpp"
#include "generated/cpp/types/CatalogCode.hpp"
#include "generated/cpp/types/CatalogNotes.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/chart/RakePoints.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <initializer_list>

namespace ledger::chart
{

namespace
{

// A chart code ("player_available") as its type; the error names the code.
Result<ledger_api::CatalogCode> getCode(const char* code) noexcept
{
  const Result<ledger_api::CatalogCode> typed = asResult(ledger_api::CatalogCode::create(code));
  return typed.value ? typed : Result<ledger_api::CatalogCode>::fail(std::string(code) + ": " + typed.error);
}

Result<OwnerTypeDef> getOwnerType(const OwnerType id, const char* code, const bool hasOwnerId) noexcept
{
  const Result<ledger_api::CatalogCode> typeCode = getCode(code);
  if (!typeCode.value)
  {
    return Result<OwnerTypeDef>::fail(typeCode.error);
  }

  return asResult(OwnerTypeDefValidator::create({
    .id           = id,
    .code         = *typeCode.value,
    .has_owner_id = hasOwnerId,
  }));
}

Result<AccountRefTypeDef> getAccountRefType(const AccountRefType id, const char* code) noexcept
{
  const Result<ledger_api::CatalogCode> typeCode = getCode(code);
  if (!typeCode.value)
  {
    return Result<AccountRefTypeDef>::fail(typeCode.error);
  }

  return asResult(AccountRefTypeDefValidator::create({
    .id   = id,
    .code = *typeCode.value,
  }));
}

Result<LinkTypeDef> getLinkType(const LinkType id, const char* code) noexcept
{
  const Result<ledger_api::CatalogCode> typeCode = getCode(code);
  if (!typeCode.value)
  {
    return Result<LinkTypeDef>::fail(typeCode.error);
  }

  return asResult(LinkTypeDefValidator::create({
    .id   = id,
    .code = *typeCode.value,
  }));
}

// Adds one account type of the chart to `catalog` (a code or notes their types refuse is the
// catalog's error).
void describeAccountType(Catalog& catalog,
                         const AccountType id,
                         const char* code,
                         const OwnerType ownerTypeId,
                         const std::optional<AccountRefType> accountRefTypeId,
                         const bool allowNegative,
                         const char* notes) noexcept
{
  const Result<ledger_api::CatalogCode> typeCode = getCode(code);
  const Result<ledger_api::CatalogNotes> words   = asResult(ledger_api::CatalogNotes::create(notes));
  if (!typeCode.value || !words.value)
  {
    catalog.addAccountType(Result<AccountTypeDef>::fail(typeCode.value ? std::string(code) + ": " + words.error : typeCode.error));
    return;
  }

  catalog.addAccountType(asResult(AccountTypeDefValidator::create({
    .id             = id,
    .code           = *typeCode.value,
    .owner_type_id  = ownerTypeId,
    .ref_type_id    = accountRefTypeId,
    .allow_negative = allowNegative,
    .notes          = *words.value,
  })));
}

// Adds one operation of the chart, version 1, enabled, with the flows it allows (a
// code its type refuses is the catalog's error).
void describeOperation(Catalog& catalog,
                       const LedgerOperation id,
                       const char* code,
                       const std::initializer_list<std::pair<AccountType, AccountType>> flows,
                       const bool requiresActor = false) noexcept
{
  const Result<ledger_api::CatalogCode> operationCode = getCode(code);
  if (!operationCode.value)
  {
    catalog.addOperation(Result<LedgerOperationDef>::fail(operationCode.error));
    return;
  }

  std::vector<AccountFlow> allowed;
  allowed.reserve(flows.size());
  for (const auto& [from, to] : flows)
  {
    allowed.push_back(expectValid(AccountFlowValidator::create({
                                    .from_type_id = from,
                                    .to_type_id   = to,
                                  }),
                                  "a flow"));
  }

  catalog.addOperation(asResult(LedgerOperationDefValidator::create({
    .operation_id      = id,
    .operation_version = version1(),
    .code              = *operationCode.value,
    .flows             = std::move(allowed),
    .requires_actor    = requiresActor,
    .enabled           = true,
  })));
}

// The chart of accounts: every AccountType's owner, ref, sign and notes.
void addAccountTypes(Catalog& catalog) noexcept
{
  using enum AccountType; // the account types by their bare names in this table

  // Player money
  describeAccountType(catalog,
                      PlayerAvailable,
                      "player_available",
                      OwnerType::Player,
                      std::nullopt,
                      false,
                      "Spendable and withdrawable money. Every credit to a player ends here unless it is locked.");
  describeAccountType(catalog,
                      PlayerInWaitlist,
                      "player_in_waitlist",
                      OwnerType::Player,
                      AccountRefType::QueueEntry,
                      false,
                      "Buy-in reserved while the player waits for a seat. Closed when the entry ends.");
  describeAccountType(catalog,
                      PlayerInPlay,
                      "player_in_play",
                      OwnerType::Player,
                      AccountRefType::GameSession,
                      false,
                      "Money brought into a game session and not yet taken out. Poker: chips on a table as of the last finished hand.");
  describeAccountType(catalog,
                      PlayerPendingWithdrawal,
                      "player_pending_withdrawal",
                      OwnerType::Player,
                      std::nullopt,
                      false,
                      "Money the player asked to withdraw, not yet paid out.");
  describeAccountType(catalog,
                      PlayerWithheld,
                      "player_withheld",
                      OwnerType::Player,
                      AccountRefType::PaymentTransaction,
                      false,
                      "Withdrawal declined by PRM: still the player's money, not playable or withdrawable. Terminal.");
  describeAccountType(catalog,
                      PlayerDepositHold,
                      "player_deposit_hold",
                      OwnerType::Player,
                      AccountRefType::PaymentTransaction,
                      false,
                      "Deposit received from the provider but held for PRM review.");
  describeAccountType(catalog,
                      PlayerBonusDeposit,
                      "player_bonus_deposit",
                      OwnerType::Player,
                      AccountRefType::Bonus,
                      false,
                      "The qualifying deposit a casino bonus locks: keyed by the deposit's uuid until the bonus activates, then by the bonus. "
                      "Playable, not withdrawable.");
  describeAccountType(catalog,
                      PlayerDebt,
                      "player_debt",
                      OwnerType::Player,
                      std::nullopt,
                      true,
                      "Player debt from a chargeback, a refund after credit or a casino rollback of spent money. Negative = owed. Deposits repay it first.");
  describeAccountType(catalog,
                      PlayerBonusWinnings,
                      "player_bonus_winnings",
                      OwnerType::Player,
                      AccountRefType::Bonus,
                      false,
                      "Real winnings held by a live casino bonus: the player's money, playable, not withdrawable until the bonus settles.");

  // Casino bonus counters, not money
  describeAccountType(catalog,
                      BonusAllowance,
                      "bonus_allowance",
                      OwnerType::Player,
                      AccountRefType::Bonus,
                      false,
                      "What a casino bonus may still pay into real money: its cash-out cap minus what it delivered (money type Allowance). "
                      "Closed when the bonus is cancelled.");
  describeAccountType(catalog,
                      BonusControlSource,
                      "bonus_control_source",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Counterpart of bonus allowances and live-bonus slots (money types Allowance and BonusSlot).");
  describeAccountType(catalog,
                      BonusLiveSlot,
                      "bonus_live_slot",
                      OwnerType::Player,
                      std::nullopt,
                      false,
                      "1 while the player has a live casino bonus in the currency (money type BonusSlot): one at a time per currency.");
  describeAccountType(catalog,
                      BonusLive,
                      "bonus_live",
                      OwnerType::Player,
                      AccountRefType::Bonus,
                      false,
                      "1 while this casino bonus is live (money type BonusSlot); closed when it settles.");
  describeAccountType(catalog,
                      PlayerRakePoints,
                      "player_rake_points",
                      OwnerType::Player,
                      std::nullopt,
                      false,
                      "The player's participation rake, exact (a RakePoints money type: millionths of a minor unit). A counter, not money: the rake itself "
                      "is in house_rake. Only grows; rakeback, deposit and referral bonuses read it and pay money rounded once.");
  describeAccountType(catalog,
                      HouseRakePointsIssuer,
                      "house_rake_points_issuer",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Counterpart of rake attribution (a RakePoints money type): minus every point issued, i.e. minus house_rake x 1,000,000. Sharded.");

  // Tournaments
  describeAccountType(catalog,
                      TournamentPool,
                      "tournament_pool",
                      OwnerType::Pool,
                      AccountRefType::Competition,
                      false,
                      "Prize pool held for the participants (a liability, not house income). Must be 0 when the tournament closes.");
  describeAccountType(catalog,
                      TournamentChipIssuer,
                      "tournament_chip_issuer",
                      OwnerType::Pool,
                      AccountRefType::Competition,
                      true,
                      "Issues a tournament's chips (money type TournamentChips): minus the chips in play. Must be 0 when the tournament closes.");

  // House income
  describeAccountType(catalog,
                      HouseRake,
                      "house_rake",
                      OwnerType::House,
                      AccountRefType::Shard,
                      false,
                      "Commission from player-vs-player games (poker rake). Sharded; who paid is on each transfer.");
  describeAccountType(catalog,
                      HouseFeeIncome,
                      "house_fee_income",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Fees the house charges and keeps, other than rake (tournament fee, withdrawal fee, a closed pool's rest). Negative only after refunds.");
  describeAccountType(
    catalog, HouseConfiscation, "house_confiscation", OwnerType::House, AccountRefType::Shard, false, "Money taken from players for good (FundsConfiscated).");
  describeAccountType(catalog,
                      HouseBonusForfeit,
                      "house_bonus_forfeit",
                      OwnerType::House,
                      AccountRefType::Shard,
                      false,
                      "Bonus money the player loses: cancel, expiry, above the max-cashout cap, wins on a dead bonus.");

  // House expenses
  describeAccountType(
    catalog, HouseBonusExpense, "house_bonus_expense", OwnerType::House, AccountRefType::Campaign, true, "Every promotional credit, per campaign.");
  describeAccountType(catalog, HouseRakebackExpense, "house_rakeback_expense", OwnerType::House, AccountRefType::Shard, true, "Rakeback returned to players.");
  describeAccountType(catalog,
                      HousePayrollExpense,
                      "house_payroll_expense",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Money paid to people for work, credited to their game balance.");
  describeAccountType(catalog,
                      HouseCompensationExpense,
                      "house_compensation_expense",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Money paid to make good a problem the house caused.");
  describeAccountType(catalog,
                      HouseOverlayExpense,
                      "house_overlay_expense",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Tournament overlay: the house tops up a guaranteed prize pool.");
  describeAccountType(
    catalog, HousePspFeeExpense, "house_psp_fee_expense", OwnerType::House, AccountRefType::Counterparty, true, "Payment-provider fees the house absorbs.");
  describeAccountType(
    catalog, HouseBadDebtExpense, "house_bad_debt_expense", OwnerType::House, AccountRefType::Shard, true, "Player debt the house writes off.");
  describeAccountType(
    catalog, HouseManagedFloat, "house_managed_float", OwnerType::House, AccountRefType::Shard, true, "Source and sink of money for house-managed players.");

  // Counterparties and operations
  describeAccountType(catalog,
                      PspClearing,
                      "psp_clearing",
                      OwnerType::External,
                      AccountRefType::Counterparty,
                      true,
                      "Money in transit with a payment provider; must match its settlement reports.");
  describeAccountType(catalog,
                      CasinoAggregatorClearing,
                      "casino_aggregator_clearing",
                      OwnerType::External,
                      AccountRefType::Counterparty,
                      true,
                      "Money in transit with a casino aggregator (net casino result, GGR).");
  describeAccountType(catalog,
                      TaxPayable,
                      "tax_payable",
                      OwnerType::External,
                      AccountRefType::Country,
                      false,
                      "Country tax we withhold from players and owe to a tax authority.");
  describeAccountType(catalog,
                      HouseFxPosition,
                      "house_fx_position",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Open currency exposure from conversions, one per currency (its money config).");
  describeAccountType(catalog,
                      HouseManualAdjustment,
                      "house_manual_adjustment",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Counterpart of manual balance edits by staff (actor and comment mandatory).");
  describeAccountType(catalog,
                      HouseOpeningBalance,
                      "house_opening_balance",
                      OwnerType::House,
                      AccountRefType::Shard,
                      true,
                      "Counterpart of balances that come from outside the ledger's history: cut-over openings, presaved balances, starting grants.");
}

// The operation registry: every LedgerOperation and the flows between account types it allows.
void addOperations(Catalog& catalog) noexcept
{
  using enum AccountType; // the account types by their bare names in this table

  // payments
  describeOperation(catalog,
                    LedgerOperation::DepositApproved,
                    "deposit_approved",
                    {{PspClearing, PlayerDebt}, {PspClearing, PlayerAvailable}, {HousePspFeeExpense, PspClearing}});
  describeOperation(catalog, LedgerOperation::DepositHeld, "deposit_held", {{PspClearing, PlayerDepositHold}});
  describeOperation(catalog, LedgerOperation::DepositReleased, "deposit_released", {{PlayerDepositHold, PlayerDebt}, {PlayerDepositHold, PlayerAvailable}});
  describeOperation(catalog, LedgerOperation::DepositRefunded, "deposit_refunded", {{PlayerDepositHold, PspClearing}});
  describeOperation(
    catalog, LedgerOperation::WithdrawalRequested, "withdrawal_requested", {{PlayerAvailable, PlayerPendingWithdrawal}, {PlayerAvailable, HouseBonusForfeit}});
  describeOperation(catalog,
                    LedgerOperation::WithdrawalPaid,
                    "withdrawal_paid",
                    {{PlayerPendingWithdrawal, PspClearing}, {PlayerPendingWithdrawal, HouseFeeIncome}, {PlayerPendingWithdrawal, TaxPayable}});
  describeOperation(catalog, LedgerOperation::WithdrawalReturned, "withdrawal_returned", {{PlayerPendingWithdrawal, PlayerAvailable}});
  describeOperation(catalog, LedgerOperation::WithdrawalWithheld, "withdrawal_withheld", {{PlayerPendingWithdrawal, PlayerWithheld}});
  describeOperation(catalog,
                    LedgerOperation::FundsConfiscated,
                    "funds_confiscated",
                    {{PlayerAvailable, HouseConfiscation}, {PlayerPendingWithdrawal, HouseConfiscation}, {PlayerWithheld, HouseConfiscation}},
                    true);
  describeOperation(catalog, LedgerOperation::DepositChargedBack, "deposit_charged_back", {{PlayerAvailable, PspClearing}, {PlayerDebt, PspClearing}});
  describeOperation(catalog, LedgerOperation::DebtWrittenOff, "debt_written_off", {{HouseBadDebtExpense, PlayerDebt}}, true);

  // poker
  describeOperation(catalog, LedgerOperation::PokerWaitlistReserved, "poker_waitlist_reserved", {{PlayerAvailable, PlayerInWaitlist}});
  describeOperation(catalog, LedgerOperation::PokerWaitlistReturned, "poker_waitlist_returned", {{PlayerInWaitlist, PlayerAvailable}});
  describeOperation(catalog,
                    LedgerOperation::PokerBoughtIn,
                    "poker_bought_in",
                    {{PlayerAvailable, PlayerInPlay}, {PlayerInWaitlist, PlayerInPlay}, {PlayerInWaitlist, PlayerAvailable}});
  describeOperation(catalog,
                    LedgerOperation::PokerHandSettled,
                    "poker_hand_settled",
                    {{PlayerInPlay, PlayerInPlay}, {PlayerInPlay, HouseRake}, {HouseRakePointsIssuer, PlayerRakePoints}});
  describeOperation(catalog, LedgerOperation::PokerCashedOut, "poker_cashed_out", {{PlayerInPlay, PlayerAvailable}});
  describeOperation(catalog, LedgerOperation::PokerRestored, "poker_restored", {{PlayerInPlay, PlayerAvailable}, {PlayerInWaitlist, PlayerAvailable}});
  describeOperation(
    catalog, LedgerOperation::PokerRakebackPaid, "poker_rakeback_paid", {{HouseRakebackExpense, PlayerAvailable}, {HouseRakebackExpense, PlayerInPlay}});
  describeOperation(catalog,
                    LedgerOperation::PokerHandNetsSettled,
                    "poker_hand_nets_settled",
                    {{PlayerInPlay, PlayerInPlay}, {PlayerInPlay, HouseRake}, {HouseRakePointsIssuer, PlayerRakePoints}});

  // tournaments
  describeOperation(catalog,
                    LedgerOperation::TournamentRefunded,
                    "tournament_refunded",
                    {{TournamentPool, PlayerAvailable}, {HouseFeeIncome, PlayerAvailable}, {PlayerInPlay, TournamentChipIssuer}});
  describeOperation(
    catalog, LedgerOperation::TournamentPrizeAwarded, "tournament_prize_awarded", {{TournamentPool, PlayerAvailable}, {HouseOverlayExpense, TournamentPool}});
  describeOperation(catalog,
                    LedgerOperation::TournamentBoughtIn,
                    "tournament_bought_in",
                    {{PlayerAvailable, TournamentPool},
                     {PlayerAvailable, HouseFeeIncome},
                     {PlayerInWaitlist, TournamentPool},
                     {PlayerInWaitlist, HouseFeeIncome},
                     {PlayerInWaitlist, PlayerAvailable},
                     {TournamentChipIssuer, PlayerInPlay}});
  describeOperation(catalog, LedgerOperation::TournamentClosed, "tournament_closed", {{TournamentPool, HouseFeeIncome}});
  describeOperation(catalog, LedgerOperation::TournamentCashedOut, "tournament_cashed_out", {{PlayerInPlay, TournamentChipIssuer}});

  // casino
  describeOperation(
    catalog,
    LedgerOperation::CasinoBetPlaced,
    "casino_bet_placed",
    {{PlayerAvailable, CasinoAggregatorClearing}, {PlayerBonusDeposit, CasinoAggregatorClearing}, {PlayerBonusWinnings, CasinoAggregatorClearing}});
  describeOperation(catalog,
                    LedgerOperation::CasinoWinPaid,
                    "casino_win_paid",
                    {{CasinoAggregatorClearing, PlayerAvailable},
                     {CasinoAggregatorClearing, HouseBonusForfeit},
                     {CasinoAggregatorClearing, PlayerBonusWinnings},
                     {BonusAllowance, BonusControlSource}});
  describeOperation(catalog,
                    LedgerOperation::CasinoRolledBack,
                    "casino_rolled_back",
                    {{CasinoAggregatorClearing, PlayerAvailable},
                     {PlayerAvailable, CasinoAggregatorClearing},
                     {PlayerDebt, CasinoAggregatorClearing},
                     {CasinoAggregatorClearing, PlayerBonusDeposit},
                     {CasinoAggregatorClearing, PlayerBonusWinnings},
                     {PlayerBonusWinnings, CasinoAggregatorClearing},
                     {CasinoAggregatorClearing, HouseBonusForfeit},
                     {HouseBonusForfeit, CasinoAggregatorClearing},
                     {BonusAllowance, BonusControlSource}});
  describeOperation(catalog, LedgerOperation::CasinoDepositReserved, "casino_deposit_reserved", {{PlayerAvailable, PlayerBonusDeposit}});
  describeOperation(catalog, LedgerOperation::CasinoDepositReleased, "casino_deposit_released", {{PlayerBonusDeposit, PlayerAvailable}});
  describeOperation(
    catalog,
    LedgerOperation::CasinoBonusActivated,
    "casino_bonus_activated",
    {{PlayerBonusDeposit, PlayerBonusDeposit}, {BonusControlSource, BonusAllowance}, {BonusControlSource, BonusLiveSlot}, {BonusControlSource, BonusLive}});
  describeOperation(catalog, LedgerOperation::CasinoBonusWinHeld, "casino_bonus_win_held", {{PlayerAvailable, PlayerBonusWinnings}});
  describeOperation(catalog,
                    LedgerOperation::CasinoBonusSettled,
                    "casino_bonus_settled",
                    {{PlayerBonusWinnings, PlayerAvailable},
                     {PlayerBonusWinnings, HouseBonusForfeit},
                     {HouseBonusExpense, PlayerAvailable},
                     {PlayerBonusDeposit, PlayerAvailable},
                     {BonusControlSource, BonusAllowance},
                     {BonusAllowance, BonusControlSource},
                     {BonusLiveSlot, BonusControlSource},
                     {BonusLive, BonusControlSource}});

  // promotions, transfers and operations
  describeOperation(catalog, LedgerOperation::PromoCredited, "promo_credited", {{HouseBonusExpense, PlayerAvailable}, {HouseBonusExpense, PlayerInPlay}});
  describeOperation(catalog, LedgerOperation::CompensationPaid, "compensation_paid", {{HouseCompensationExpense, PlayerAvailable}});
  describeOperation(catalog, LedgerOperation::PayrollPaid, "payroll_paid", {{HousePayrollExpense, PlayerAvailable}, {PlayerAvailable, HousePayrollExpense}});
  describeOperation(catalog, LedgerOperation::P2pTransferred, "p2p_transferred", {{PlayerAvailable, PlayerAvailable}});
  describeOperation(catalog, LedgerOperation::ManagedToppedUp, "managed_topped_up", {{HouseManagedFloat, PlayerAvailable}});
  describeOperation(catalog, LedgerOperation::ManagedFlushed, "managed_flushed", {{PlayerAvailable, HouseManagedFloat}});
  describeOperation(
    catalog, LedgerOperation::BalanceAdjusted, "balance_adjusted", {{HouseManualAdjustment, PlayerAvailable}, {PlayerAvailable, HouseManualAdjustment}}, true);
  describeOperation(catalog,
                    LedgerOperation::BalanceOpened,
                    "balance_opened",
                    {{HouseOpeningBalance, PlayerAvailable},
                     {HouseOpeningBalance, PlayerInPlay},
                     {HouseOpeningBalance, PlayerInWaitlist},
                     {HouseOpeningBalance, PlayerPendingWithdrawal},
                     {HouseOpeningBalance, PlayerWithheld}});
  describeOperation(
    catalog, LedgerOperation::CurrencyConverted, "currency_converted", {{PlayerAvailable, HouseFxPosition}, {HouseFxPosition, PlayerAvailable}});
}

// Invariant I11's link: the rake points issued (-Σ house_rake_points_issuer) are house_rake x
// kRakePointsPerMinor, per money config.
Result<BalanceLinkDef> getRakePointsLink() noexcept
{
  const Result<ledger_api::CatalogCode> code = getCode("rake_points");
  const Result<PositiveCents> ratio          = asResult(PositiveCents::create(kRakePointsPerMinor));
  if (!code.value || !ratio.value)
  {
    return Result<BalanceLinkDef>::fail(code.value ? ratio.error : code.error);
  }

  return asResult(BalanceLinkDefValidator::create({
    .name                   = *code.value,
    .source_account_type_id = AccountType::HouseRake,
    .target_account_type_id = AccountType::HouseRakePointsIssuer,
    .ratio                  = *ratio.value,
  }));
}

} // namespace

std::shared_ptr<Catalog> getStandardCatalog() noexcept
{
  const auto catalog = std::make_shared<Catalog>();
  catalog->addOwnerType(getOwnerType(OwnerType::Player, "player", true));
  catalog->addOwnerType(getOwnerType(OwnerType::House, "house", false));
  catalog->addOwnerType(getOwnerType(OwnerType::External, "external", false));
  catalog->addOwnerType(getOwnerType(OwnerType::Pool, "pool", false));

  catalog->addAccountRefType(getAccountRefType(AccountRefType::GameSession, "game_session"));
  catalog->addAccountRefType(getAccountRefType(AccountRefType::QueueEntry, "queue_entry"));
  catalog->addAccountRefType(getAccountRefType(AccountRefType::Competition, "competition"));
  catalog->addAccountRefType(getAccountRefType(AccountRefType::Counterparty, "counterparty"));
  catalog->addAccountRefType(getAccountRefType(AccountRefType::Campaign, "campaign"));
  catalog->addAccountRefType(getAccountRefType(AccountRefType::Bonus, "bonus"));
  catalog->addAccountRefType(getAccountRefType(AccountRefType::Shard, "shard"));
  catalog->addAccountRefType(getAccountRefType(AccountRefType::PaymentTransaction, "payment_transaction"));
  catalog->addAccountRefType(getAccountRefType(AccountRefType::Country, "country"));

  catalog->addLinkType(getLinkType(LinkType::PaymentTransaction, "payment_transaction"));
  catalog->addLinkType(getLinkType(LinkType::PaymentTransactionState, "payment_transaction_state"));
  catalog->addLinkType(getLinkType(LinkType::GameSession, "game_session"));
  catalog->addLinkType(getLinkType(LinkType::GameRound, "game_round"));
  catalog->addLinkType(getLinkType(LinkType::Competition, "competition"));
  catalog->addLinkType(getLinkType(LinkType::AggregatorTx, "aggregator_tx"));
  catalog->addLinkType(getLinkType(LinkType::ProviderTx, "provider_tx"));
  catalog->addLinkType(getLinkType(LinkType::Bonus, "bonus"));
  catalog->addLinkType(getLinkType(LinkType::RestoreRun, "restore_run"));
  catalog->addLinkType(getLinkType(LinkType::Campaign, "campaign"));
  catalog->addLinkType(getLinkType(LinkType::JournalEntry, "journal_entry"));

  addAccountTypes(*catalog);
  addOperations(*catalog);
  catalog->addBalanceLink(getRakePointsLink(), getRakePointsMoneyConfig);
  return catalog;
}

} // namespace ledger::chart
