#include "ledger/templates/chart.h"

#include <map>
#include <sstream>

namespace ledger::chart
{

namespace
{

void accountTypes(Catalog& c)
{
  using enum AccountType;
  const auto add = [&](AccountType id, const char* code, OwnerType o, std::optional<RefType> r, bool neg, const char* notes)
  {
    c.addAccountType(AccountTypeDef{
      .id            = id,
      .code          = code,
      .ownerType     = o,
      .refType       = r,
      .allowNegative = neg,
      .notes         = notes,
    });
  };

  add(PlayerAvailable,
      "player_available",
      OwnerType::Player,
      std::nullopt,
      false,
      "Spendable and withdrawable money. Every credit to a player ends here unless it is locked.");
  add(PlayerInWaitlist,
      "player_in_waitlist",
      OwnerType::Player,
      RefType::QueueEntry,
      false,
      "Buy-in reserved while the player waits for a seat. Closed when the entry ends.");
  add(PlayerInPlay,
      "player_in_play",
      OwnerType::Player,
      RefType::GameSession,
      false,
      "Money brought into a game session and not yet taken out. Poker: chips on a table as of the last finished hand.");
  add(PlayerPendingWithdrawal, "player_pending_withdrawal", OwnerType::Player, std::nullopt, false, "Money the player asked to withdraw, not yet paid out.");
  add(PlayerWithheld,
      "player_withheld",
      OwnerType::Player,
      RefType::Transaction,
      false,
      "Withdrawal declined by PRM: still the player's money, not playable or withdrawable. Terminal.");
  add(PlayerDepositHold, "player_deposit_hold", OwnerType::Player, RefType::Transaction, false, "Deposit received from the provider but held for PRM review.");
  add(PlayerBonusLocked,
      "player_bonus_locked",
      OwnerType::Player,
      RefType::Bonus,
      false,
      "Casino bonus money, one ledger account per activated bonus. Playable on eligible games, not withdrawable.");
  add(PlayerRestricted,
      "player_restricted",
      OwnerType::Player,
      RefType::Bonus,
      false,
      "Deposit money a casino bonus locks: the qualifying deposit, keyed by the deposit's uuid until the bonus activates, then by the bonus. "
      "Playable, not withdrawable.");
  add(PlayerReceivable,
      "player_receivable",
      OwnerType::Player,
      std::nullopt,
      true,
      "Player debt from a chargeback, a post-credit refund or a casino rollback of spent money. Negative = owed. Deposits repay it first.");
  add(PlayerBonusWinnings,
      "player_bonus_winnings",
      OwnerType::Player,
      RefType::Bonus,
      false,
      "Real winnings held by a live casino bonus: the player's money, playable, not withdrawable until the bonus settles.");

  add(BonusWagerRequired,
      "bonus_wager_required",
      OwnerType::Player,
      RefType::Bonus,
      true,
      "Wagering requirement (WAGER unit). Opened at activation at -requirement.");
  add(BonusWagered,
      "bonus_wagered",
      OwnerType::Player,
      RefType::Bonus,
      false,
      "Wagering done so far (WAGER unit). Requirement met when it reaches the requirement.");
  add(BonusWagerSource, "bonus_wager_source", OwnerType::House, std::nullopt, true, "Counterpart of wagering requirements and contributions (WAGER unit).");
  add(BonusAllowance,
      "bonus_allowance",
      OwnerType::Player,
      RefType::Bonus,
      false,
      "What a casino bonus may still pay into real money: its cash-out cap minus what it delivered (ALLOWANCE unit). "
      "Closed when the bonus is cancelled.");
  add(BonusControlSource,
      "bonus_control_source",
      OwnerType::House,
      std::nullopt,
      true,
      "Counterpart of bonus allowances and live-bonus slots (ALLOWANCE and SLOT units).");
  add(BonusLiveSlot,
      "bonus_live_slot",
      OwnerType::Player,
      std::nullopt,
      false,
      "1 while the player has a live casino bonus in the currency (SLOT unit): one at a time per currency.");
  add(BonusLive, "bonus_live", OwnerType::Player, RefType::Bonus, false, "1 while this casino bonus is live (SLOT unit); closed when it settles.");
  add(PlayerRakePoints,
      "player_rake_points",
      OwnerType::Player,
      std::nullopt,
      false,
      "The player's participation rake, exact (RAKE_POINTS unit: millionths of a minor unit). Only grows; rakeback, deposit and "
      "referral bonuses read it and pay money rounded once.");
  add(RakePointsIssuer,
      "rake_points_issuer",
      OwnerType::House,
      RefType::Shard,
      true,
      "Counterpart of rake attribution (RAKE_POINTS unit): minus every point issued, i.e. minus house_rake x 1,000,000. Sharded.");

  add(TournamentPool,
      "tournament_pool",
      OwnerType::Pool,
      RefType::Competition,
      false,
      "Prize pool held for the participants (a liability, not house income). Must be 0 when the tournament closes.");
  add(TournamentChipIssuer,
      "tournament_chip_issuer",
      OwnerType::Pool,
      RefType::Competition,
      true,
      "Issues a tournament's chips (TournamentChips unit): minus the chips in play. Must be 0 when the tournament closes.");

  add(HouseRake,
      "house_rake",
      OwnerType::House,
      RefType::Shard,
      false,
      "Commission from player-vs-player games (poker rake). Sharded; who paid is on each transfer.");
  add(HouseFeeIncome,
      "house_fee_income",
      OwnerType::House,
      RefType::Shard,
      true,
      "Fees the house charges and keeps, other than rake (tournament fee, withdrawal fee). Negative only after refunds.");
  add(
    HouseConfiscation, "house_confiscation", OwnerType::House, std::nullopt, false, "Money taken from a player for good by the dedicated confiscation reason.");
  add(HouseBonusForfeit,
      "house_bonus_forfeit",
      OwnerType::House,
      std::nullopt,
      false,
      "Bonus money the player loses: cancel, expiry, above the max-cashout cap, wins on a dead bonus.");

  add(HouseBonusExpense, "house_bonus_expense", OwnerType::House, RefType::Campaign, true, "Every promotional credit, per campaign.");
  add(HouseRakebackExpense, "house_rakeback_expense", OwnerType::House, std::nullopt, true, "Rakeback returned to players.");
  add(HousePayrollExpense, "house_payroll_expense", OwnerType::House, std::nullopt, true, "Money paid to people for work, credited to their game balance.");
  add(HouseCompensationExpense, "house_compensation_expense", OwnerType::House, std::nullopt, true, "Money paid to make good a problem the house caused.");
  add(HouseOverlayExpense, "house_overlay_expense", OwnerType::House, std::nullopt, true, "Tournament overlay: the house tops up a guaranteed prize pool.");
  add(HousePspFeeExpense, "house_psp_fee_expense", OwnerType::House, RefType::Counterparty, true, "Payment-provider fees the house absorbs.");
  add(HouseBadDebtExpense, "house_bad_debt_expense", OwnerType::House, std::nullopt, true, "Player debt the house writes off.");
  add(HouseManagedFloat, "house_managed_float", OwnerType::House, std::nullopt, true, "Source and sink of money for house-managed players.");

  add(ProviderClearing,
      "provider_clearing",
      OwnerType::External,
      RefType::Counterparty,
      true,
      "Money in transit with a payment provider; must match its settlement reports.");
  add(CasinoAggregatorClearing,
      "casino_aggregator_clearing",
      OwnerType::External,
      RefType::Counterparty,
      true,
      "Money in transit with a casino aggregator (net casino result, GGR).");
  add(TaxPayable, "tax_payable", OwnerType::External, RefType::Country, false, "Country tax we withhold from players and owe to a tax authority.");
  add(FxPosition, "fx_position", OwnerType::House, std::nullopt, true, "Open currency exposure from conversions, one per currency (the unit).");
  add(
    ManualAdjustment, "manual_adjustment", OwnerType::House, std::nullopt, true, "Counterpart of manual balance edits by staff (actor and comment mandatory).");
  add(MigrationOpening,
      "migration_opening",
      OwnerType::House,
      std::nullopt,
      true,
      "Counterpart of balances that come from outside the ledger's history: cut-over openings, presaved balances, starting grants.");
}

void templates(Catalog& c)
{
  using enum AccountType;
  using F        = std::set<std::pair<AccountType, AccountType>>;
  const auto add = [&](JournalTemplate id, const char* code, F flows, bool requiresActor = false)
  {
    c.addTemplate(TemplateDef{
      .ref           = v1(id),
      .code          = code,
      .flows         = std::move(flows),
      .requiresActor = requiresActor,
    });
  };

  // payments
  add(JournalTemplate::DepositApprove,
      "deposit_approve",
      {{ProviderClearing, PlayerReceivable}, {ProviderClearing, PlayerAvailable}, {HousePspFeeExpense, ProviderClearing}});
  add(JournalTemplate::DepositHold, "deposit_hold", {{ProviderClearing, PlayerDepositHold}});
  add(JournalTemplate::DepositHoldRelease, "deposit_hold_release", {{PlayerDepositHold, PlayerReceivable}, {PlayerDepositHold, PlayerAvailable}});
  add(JournalTemplate::DepositHoldRefund, "deposit_hold_refund", {{PlayerDepositHold, ProviderClearing}});
  add(JournalTemplate::WithdrawalRequest, "withdrawal_request", {{PlayerAvailable, PlayerPendingWithdrawal}, {PlayerAvailable, HouseBonusForfeit}});
  add(JournalTemplate::WithdrawalPaid,
      "withdrawal_paid",
      {{PlayerPendingWithdrawal, ProviderClearing}, {PlayerPendingWithdrawal, HouseFeeIncome}, {PlayerPendingWithdrawal, TaxPayable}});
  add(JournalTemplate::WithdrawalReturn, "withdrawal_return", {{PlayerPendingWithdrawal, PlayerAvailable}});
  add(JournalTemplate::WithdrawalWithhold, "withdrawal_withhold", {{PlayerPendingWithdrawal, PlayerWithheld}});
  add(JournalTemplate::Confiscation,
      "confiscation",
      {{PlayerAvailable, HouseConfiscation}, {PlayerPendingWithdrawal, HouseConfiscation}, {PlayerWithheld, HouseConfiscation}},
      true);
  add(JournalTemplate::Chargeback, "chargeback", {{PlayerAvailable, ProviderClearing}, {PlayerReceivable, ProviderClearing}});
  add(JournalTemplate::DebtWriteOff, "debt_write_off", {{HouseBadDebtExpense, PlayerReceivable}}, true);

  // poker
  add(JournalTemplate::WaitlistReserve, "waitlist_reserve", {{PlayerAvailable, PlayerInWaitlist}});
  add(JournalTemplate::WaitlistReturn, "waitlist_return", {{PlayerInWaitlist, PlayerAvailable}});
  add(JournalTemplate::BuyIn, "buy_in", {{PlayerAvailable, PlayerInPlay}, {PlayerInWaitlist, PlayerInPlay}, {PlayerInWaitlist, PlayerAvailable}});
  add(JournalTemplate::HandSettlement, "hand_settlement", {{PlayerInPlay, PlayerInPlay}, {PlayerInPlay, HouseRake}, {RakePointsIssuer, PlayerRakePoints}});
  add(JournalTemplate::Cashout, "cashout", {{PlayerInPlay, PlayerAvailable}});
  add(JournalTemplate::MaintenanceRestore, "maintenance_restore", {{PlayerInPlay, PlayerAvailable}, {PlayerInWaitlist, PlayerAvailable}});
  add(JournalTemplate::Rakeback, "rakeback", {{HouseRakebackExpense, PlayerAvailable}, {HouseRakebackExpense, PlayerInPlay}});
  add(
    JournalTemplate::HandSettlementNet, "hand_settlement_net", {{PlayerInPlay, PlayerInPlay}, {PlayerInPlay, HouseRake}, {RakePointsIssuer, PlayerRakePoints}});

  // tournaments
  add(JournalTemplate::TournamentRegister, "tournament_register", {{PlayerAvailable, TournamentPool}, {PlayerAvailable, HouseFeeIncome}});
  add(JournalTemplate::TournamentUnregister,
      "tournament_unregister",
      {{TournamentPool, PlayerAvailable}, {HouseFeeIncome, PlayerAvailable}, {PlayerInPlay, TournamentChipIssuer}});
  add(JournalTemplate::TournamentOverlay, "tournament_overlay", {{HouseOverlayExpense, TournamentPool}});
  add(JournalTemplate::TournamentPrize, "tournament_prize", {{TournamentPool, PlayerAvailable}, {HouseOverlayExpense, TournamentPool}});
  add(JournalTemplate::TournamentBuyIn,
      "tournament_buy_in",
      {{PlayerAvailable, TournamentPool},
       {PlayerAvailable, HouseFeeIncome},
       {PlayerInWaitlist, TournamentPool},
       {PlayerInWaitlist, HouseFeeIncome},
       {PlayerInWaitlist, PlayerAvailable},
       {TournamentChipIssuer, PlayerInPlay}});
  add(JournalTemplate::TournamentChips, "tournament_chips", {{TournamentChipIssuer, PlayerInPlay}, {PlayerInPlay, TournamentChipIssuer}});
  add(JournalTemplate::TournamentClose, "tournament_close", {{TournamentPool, HouseFeeIncome}});

  // casino
  add(JournalTemplate::CasinoBonusActivate,
      "casino_bonus_activate",
      {{HouseBonusExpense, PlayerBonusLocked}, {PlayerAvailable, PlayerRestricted}, {BonusWagerRequired, BonusWagerSource}});
  add(JournalTemplate::CasinoBet,
      "casino_bet",
      {{PlayerAvailable, CasinoAggregatorClearing},
       {PlayerRestricted, CasinoAggregatorClearing},
       {PlayerBonusLocked, CasinoAggregatorClearing},
       {BonusWagerSource, BonusWagered},
       {PlayerBonusLocked, PlayerAvailable},
       {PlayerBonusLocked, HouseBonusForfeit},
       {PlayerRestricted, PlayerAvailable},
       {PlayerBonusWinnings, CasinoAggregatorClearing}});
  add(JournalTemplate::CasinoWin,
      "casino_win",
      {{CasinoAggregatorClearing, PlayerAvailable},
       {CasinoAggregatorClearing, PlayerBonusLocked},
       {CasinoAggregatorClearing, HouseBonusForfeit},
       {CasinoAggregatorClearing, PlayerBonusWinnings},
       {BonusAllowance, BonusControlSource}});
  add(JournalTemplate::CasinoBonusEnd,
      "casino_bonus_end",
      {{PlayerBonusLocked, HouseBonusForfeit}, {PlayerRestricted, PlayerAvailable}, {PlayerBonusLocked, PlayerAvailable}});
  add(JournalTemplate::CasinoRollback,
      "casino_rollback",
      {{CasinoAggregatorClearing, PlayerAvailable},
       {PlayerAvailable, CasinoAggregatorClearing},
       {PlayerReceivable, CasinoAggregatorClearing},
       {CasinoAggregatorClearing, PlayerRestricted},
       {CasinoAggregatorClearing, PlayerBonusWinnings},
       {PlayerBonusWinnings, CasinoAggregatorClearing},
       {CasinoAggregatorClearing, HouseBonusForfeit},
       {HouseBonusForfeit, CasinoAggregatorClearing},
       {BonusAllowance, BonusControlSource}});
  add(JournalTemplate::CasinoDepositReserve, "casino_deposit_reserve", {{PlayerAvailable, PlayerRestricted}});
  add(JournalTemplate::CasinoDepositRelease, "casino_deposit_release", {{PlayerRestricted, PlayerAvailable}});
  add(JournalTemplate::CasinoWalletActivate,
      "casino_wallet_activate",
      {{PlayerRestricted, PlayerRestricted}, {BonusControlSource, BonusAllowance}, {BonusControlSource, BonusLiveSlot}, {BonusControlSource, BonusLive}});
  add(JournalTemplate::CasinoWalletHold, "casino_wallet_hold", {{PlayerAvailable, PlayerBonusWinnings}});
  add(JournalTemplate::CasinoWalletSettle,
      "casino_wallet_settle",
      {{PlayerBonusWinnings, PlayerAvailable},
       {PlayerBonusWinnings, HouseBonusForfeit},
       {HouseBonusExpense, PlayerAvailable},
       {PlayerRestricted, PlayerAvailable},
       {BonusControlSource, BonusAllowance},
       {BonusAllowance, BonusControlSource},
       {BonusLiveSlot, BonusControlSource},
       {BonusLive, BonusControlSource}});

  // promotions and transfers
  add(JournalTemplate::PromoCredit, "promo_credit", {{HouseBonusExpense, PlayerAvailable}, {HouseBonusExpense, PlayerInPlay}});
  add(JournalTemplate::Compensation, "compensation", {{HouseCompensationExpense, PlayerAvailable}});
  add(JournalTemplate::Payroll, "payroll", {{HousePayrollExpense, PlayerAvailable}, {PlayerAvailable, HousePayrollExpense}});
  add(JournalTemplate::P2pTransfer, "p2p_transfer", {{PlayerAvailable, PlayerAvailable}});
  add(JournalTemplate::ManagedFloat, "managed_float", {{HouseManagedFloat, PlayerAvailable}, {PlayerAvailable, HouseManagedFloat}});

  // operational
  add(JournalTemplate::ManualAdjustment, "manual_adjustment", {{ManualAdjustment, PlayerAvailable}, {PlayerAvailable, ManualAdjustment}}, true);
  add(JournalTemplate::OpeningBalance,
      "opening_balance",
      {{MigrationOpening, PlayerAvailable},
       {MigrationOpening, PlayerInPlay},
       {MigrationOpening, PlayerInWaitlist},
       {MigrationOpening, PlayerPendingWithdrawal},
       {MigrationOpening, PlayerWithheld}});
  add(JournalTemplate::FxConversion, "fx_conversion", {{PlayerAvailable, FxPosition}, {FxPosition, PlayerAvailable}});
}

std::string sqlString(const std::string& s)
{
  std::string out = "'";
  for (const char ch : s)
  {
    if (ch == '\'')
    {
      out += "''"; // standard SQL: only the quote is doubled
    }
    else
    {
      out += ch;
    }
  }
  return out + "'";
}

} // namespace

std::shared_ptr<Catalog> standardCatalog()
{
  const auto c = std::make_shared<Catalog>();
  c->addOwnerType({OwnerType::Player, "player", true});
  c->addOwnerType({OwnerType::House, "house", false});
  c->addOwnerType({OwnerType::External, "external", false});
  c->addOwnerType({OwnerType::Pool, "pool", false});

  c->addRefType({RefType::GameSession, "game_session"});
  c->addRefType({RefType::QueueEntry, "queue_entry"});
  c->addRefType({RefType::Competition, "competition"});
  c->addRefType({RefType::Counterparty, "counterparty"});
  c->addRefType({RefType::Campaign, "campaign"});
  c->addRefType({RefType::Bonus, "bonus"});
  c->addRefType({RefType::Shard, "shard"});
  c->addRefType({RefType::Transaction, "transaction"});
  c->addRefType({RefType::Country, "country"});

  c->addLinkType({LinkType::PaymentTransaction, "payment_transaction"});
  c->addLinkType({LinkType::PaymentTransactionState, "payment_transaction_state"});
  c->addLinkType({LinkType::GameSession, "game_session"});
  c->addLinkType({LinkType::GameRound, "game_round"});
  c->addLinkType({LinkType::Competition, "competition"});
  c->addLinkType({LinkType::AggregatorTx, "aggregator_tx"});
  c->addLinkType({LinkType::ProviderTx, "provider_tx"});
  c->addLinkType({LinkType::Bonus, "bonus"});
  c->addLinkType({LinkType::RestoreRun, "restore_run"});
  c->addLinkType({LinkType::Campaign, "campaign"});
  c->addLinkType({LinkType::JournalEntry, "journal_entry"});

  accountTypes(*c);
  templates(*c);
  c->addBalanceLink({
    .name       = "rake_points",
    .source     = AccountType::HouseRake,
    .target     = AccountType::RakePointsIssuer,
    .ratio      = kRakePointsPerMinor,
    .targetUnit = rakePointsUnit,
  });
  return c;
}

std::string seedSql(const Catalog& c)
{
  std::ostringstream o;
  o << "-- Generated from ledger::chart::standardCatalog() (ledger/src/templates/chart.cpp). Do not edit by\n"
       "-- hand: a test fails when this file and the C++ catalog differ. Regenerate with ledger_seed_sql.\n\n"
       "-- migrate:up\n";
  for (const auto& [id, d] : c.ownerTypes())
  {
    o << "INSERT INTO ledger_owner_type (id, code, has_owner_id) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", " << sqlString(d.code) << ", "
      << (d.hasOwnerId ? "TRUE" : "FALSE") << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.refTypes())
  {
    o << "INSERT INTO ledger_ref_type (id, code) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", " << sqlString(d.code) << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.linkTypes())
  {
    o << "INSERT INTO ledger_link_type (id, code) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", " << sqlString(d.code) << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.accountTypes())
  {
    o << "INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (" << std::to_string(ledger_api::toInt(id))
      << ", " << sqlString(d.code) << ", " << std::to_string(ledger_api::toInt(d.ownerType)) << ", "
      << (d.refType ? std::to_string(ledger_api::toInt(*d.refType)) : std::string("NULL")) << ", " << (d.allowNegative ? "TRUE" : "FALSE") << ", "
      << sqlString(d.notes) << ");\n";
  }
  o << "\n-- migrate:down\n"
       "DELETE FROM ledger_account_type;\n"
       "DELETE FROM ledger_link_type;\n"
       "DELETE FROM ledger_ref_type;\n"
       "DELETE FROM ledger_owner_type;\n";
  return o.str();
}

std::optional<Unit> rakePointsUnit(const Unit& rake)
{
  const auto points = [&]() -> std::optional<MoneyType>
  {
    switch (rake.moneyType)
    {
      case MoneyType::RealMoney:
        return MoneyType::RakePointsRealMoney;
      case MoneyType::PlayMoney:
        return MoneyType::RakePointsPlayMoney;
      case MoneyType::TournamentMoney:
        return MoneyType::RakePointsTournamentMoney;
      case MoneyType::TournamentChips:
        return MoneyType::RakePointsTournamentChips;
      case MoneyType::Token:
        return MoneyType::RakePointsToken;
      default:
        return std::nullopt; // the ledger's own units are never raked
    }
  }();
  return points ? std::optional<Unit>(Unit{
                    .moneyType = *points,
                    .currency  = rake.currency,
                  })
                : std::nullopt;
}

TemplateRef v1(JournalTemplate id)
{
  return TemplateRef{
    .id      = id,
    .version = 1,
  };
}

AccountKey playerKey(AccountType type, OwnerId player, Unit unit, std::string ref)
{
  return AccountKey{
    .type  = type,
    .owner = player,
    .unit  = unit,
    .ref   = std::move(ref),
  };
}

AccountKey houseKey(AccountType type, Unit unit, std::string ref)
{
  return AccountKey{
    .type  = type,
    .owner = 0,
    .unit  = unit,
    .ref   = std::move(ref),
  };
}

} // namespace ledger::chart
