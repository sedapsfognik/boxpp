#include "ledger/templates/chart.h"

#include <cctype>
#include <map>
#include <sstream>

namespace ledger::chart
{

namespace
{

void accountTypes(Catalog& c)
{
  using namespace acct;
  auto add = [&](AccountTypeId id, const char* code, OwnerKindId o, std::optional<RefKindId> r, bool neg, const char* notes)
  {
    c.addAccountType(AccountTypeDef{ id, code, o, r, neg, notes });
  };

  add(PlayerAvailable,
      "player_available",
      owner::Player,
      std::nullopt,
      false,
      "Spendable and withdrawable money. Every credit to a player ends here unless it is locked.");
  add(PlayerInWaitlist,
      "player_in_waitlist",
      owner::Player,
      ref::QueueEntry,
      false,
      "Buy-in reserved while the player waits for a seat. Closed when the entry ends.");
  add(PlayerInPlay,
      "player_in_play",
      owner::Player,
      ref::GameSession,
      false,
      "Money brought into a game session and not yet taken out. Poker: chips on a table as of the last finished hand.");
  add(PlayerPendingWithdrawal, "player_pending_withdrawal", owner::Player, std::nullopt, false, "Money the player asked to withdraw, not yet paid out.");
  add(PlayerWithheld,
      "player_withheld",
      owner::Player,
      ref::Transaction,
      false,
      "Withdrawal declined by PRM: still the player's money, not playable or withdrawable. Terminal.");
  add(PlayerDepositHold, "player_deposit_hold", owner::Player, ref::Transaction, false, "Deposit received from the provider but held for PRM review.");
  add(PlayerBonusLocked,
      "player_bonus_locked",
      owner::Player,
      ref::Bonus,
      false,
      "Casino bonus money, one ledger account per activated bonus. Playable on eligible games, not withdrawable.");
  add(PlayerRestricted,
      "player_restricted",
      owner::Player,
      ref::Bonus,
      false,
      "Deposit money a casino bonus locks: the qualifying deposit, keyed by the deposit's uuid until the bonus activates, then by the bonus. "
      "Playable, not withdrawable.");
  add(PlayerReceivable,
      "player_receivable",
      owner::Player,
      std::nullopt,
      true,
      "Player debt from a chargeback, a post-credit refund or a casino rollback of spent money. Negative = owed. Deposits repay it first.");
  add(PlayerBonusWinnings,
      "player_bonus_winnings",
      owner::Player,
      ref::Bonus,
      false,
      "Real winnings held by a live casino bonus: the player's money, playable, not withdrawable until the bonus settles.");

  add(BonusWagerRequired, "bonus_wager_required", owner::Player, ref::Bonus, true, "Wagering requirement (WAGER unit). Opened at activation at -requirement.");
  add(BonusWagered, "bonus_wagered", owner::Player, ref::Bonus, false, "Wagering done so far (WAGER unit). Requirement met when it reaches the requirement.");
  add(BonusWagerSource, "bonus_wager_source", owner::House, std::nullopt, true, "Counterpart of wagering requirements and contributions (WAGER unit).");
  add(BonusAllowance,
      "bonus_allowance",
      owner::Player,
      ref::Bonus,
      false,
      "What a casino bonus may still pay into real money: its cash-out cap minus what it delivered (ALLOWANCE unit). "
      "Closed when the bonus is cancelled.");
  add(BonusControlSource,
      "bonus_control_source",
      owner::House,
      std::nullopt,
      true,
      "Counterpart of bonus allowances and live-bonus slots (ALLOWANCE and SLOT units).");
  add(BonusLiveSlot, "bonus_live_slot", owner::Player, std::nullopt, false, "1 while the player has a live casino bonus (SLOT unit): one at a time, across currencies.");
  add(BonusLive, "bonus_live", owner::Player, ref::Bonus, false, "1 while this casino bonus is live (SLOT unit); closed when it settles.");
  add(PlayerRakePoints,
      "player_rake_points",
      owner::Player,
      std::nullopt,
      false,
      "The player's participation rake, exact (RAKE_POINTS unit: millionths of a minor unit). Only grows; rakeback, deposit and "
      "referral bonuses read it and pay money rounded once.");
  add(RakePointsIssuer,
      "rake_points_issuer",
      owner::House,
      ref::Shard,
      true,
      "Counterpart of rake attribution (RAKE_POINTS unit): minus every point issued, i.e. minus house_rake x 1,000,000. Sharded.");

  add(TournamentPool,
      "tournament_pool",
      owner::Pool,
      ref::Competition,
      false,
      "Prize pool held for the participants (a liability, not house income). Must be 0 when the tournament closes.");
  add(TournamentChipIssuer,
      "tournament_chip_issuer",
      owner::Pool,
      ref::Competition,
      true,
      "Issues a tournament's chips (TournamentChips unit): minus the chips in play. Must be 0 when the tournament closes.");

  add(HouseRake, "house_rake", owner::House, ref::Shard, false, "Commission from player-vs-player games (poker rake). Sharded; who paid is on each transfer.");
  add(HouseFeeIncome,
      "house_fee_income",
      owner::House,
      ref::Shard,
      true,
      "Fees the house charges and keeps, other than rake (tournament fee, withdrawal fee). Negative only after refunds.");
  add(HouseConfiscation, "house_confiscation", owner::House, std::nullopt, false, "Money taken from a player for good by the dedicated confiscation reason.");
  add(HouseBonusForfeit,
      "house_bonus_forfeit",
      owner::House,
      std::nullopt,
      false,
      "Bonus money the player loses: cancel, expiry, above the max-cashout cap, wins on a dead bonus.");

  add(HouseBonusExpense, "house_bonus_expense", owner::House, ref::Campaign, true, "Every promotional credit, per campaign.");
  add(HouseRakebackExpense, "house_rakeback_expense", owner::House, std::nullopt, true, "Rakeback returned to players.");
  add(HousePayrollExpense, "house_payroll_expense", owner::House, std::nullopt, true, "Money paid to people for work, credited to their game balance.");
  add(HouseCompensationExpense, "house_compensation_expense", owner::House, std::nullopt, true, "Money paid to make good a problem the house caused.");
  add(HouseOverlayExpense, "house_overlay_expense", owner::House, std::nullopt, true, "Tournament overlay: the house tops up a guaranteed prize pool.");
  add(HousePspFeeExpense, "house_psp_fee_expense", owner::House, ref::Counterparty, true, "Payment-provider fees the house absorbs.");
  add(HouseBadDebtExpense, "house_bad_debt_expense", owner::House, std::nullopt, true, "Player debt the house writes off.");
  add(HouseManagedFloat, "house_managed_float", owner::House, std::nullopt, true, "Source and sink of money for house-managed players.");

  add(ProviderClearing,
      "provider_clearing",
      owner::External,
      ref::Counterparty,
      true,
      "Money in transit with a payment provider; must match its settlement reports.");
  add(CasinoAggregatorClearing,
      "casino_aggregator_clearing",
      owner::External,
      ref::Counterparty,
      true,
      "Money in transit with a casino aggregator (net casino result, GGR).");
  add(TaxPayable, "tax_payable", owner::External, ref::Country, false, "Country tax we withhold from players and owe to a tax authority.");
  add(FxPosition, "fx_position", owner::House, std::nullopt, true, "Open currency exposure from conversions, one per currency (the unit).");
  add(ManualAdjustment, "manual_adjustment", owner::House, std::nullopt, true, "Counterpart of manual balance edits by staff (actor and comment mandatory).");
  add(MigrationOpening, "migration_opening", owner::House, std::nullopt, true, "Counterpart of balances that come from outside the ledger's history: cut-over openings, presaved balances, starting grants.");
}

void templates(Catalog& c)
{
  using namespace acct;
  using F  = std::set<std::pair<AccountTypeId, AccountTypeId>>;
  auto add = [&](TemplateId id, const char* code, F flows, bool requiresActor = false)
  {
    TemplateDef d;
    d.ref           = tpl::v1(id);
    d.code          = code;
    d.flows         = std::move(flows);
    d.requiresActor = requiresActor;
    c.addTemplate(std::move(d));
  };

  // payments
  add(tpl::DepositApprove,
      "deposit_approve",
      { { ProviderClearing, PlayerReceivable }, { ProviderClearing, PlayerAvailable }, { HousePspFeeExpense, ProviderClearing } });
  add(tpl::DepositHold, "deposit_hold", { { ProviderClearing, PlayerDepositHold } });
  add(tpl::DepositHoldRelease, "deposit_hold_release", { { PlayerDepositHold, PlayerReceivable }, { PlayerDepositHold, PlayerAvailable } });
  add(tpl::DepositHoldRefund, "deposit_hold_refund", { { PlayerDepositHold, ProviderClearing } });
  add(tpl::WithdrawalRequest, "withdrawal_request", { { PlayerAvailable, PlayerPendingWithdrawal }, { PlayerAvailable, HouseBonusForfeit } });
  add(tpl::WithdrawalPaid,
      "withdrawal_paid",
      { { PlayerPendingWithdrawal, ProviderClearing }, { PlayerPendingWithdrawal, HouseFeeIncome }, { PlayerPendingWithdrawal, TaxPayable } });
  add(tpl::WithdrawalReturn, "withdrawal_return", { { PlayerPendingWithdrawal, PlayerAvailable } });
  add(tpl::WithdrawalWithhold, "withdrawal_withhold", { { PlayerPendingWithdrawal, PlayerWithheld } });
  add(tpl::Confiscation,
      "confiscation",
      { { PlayerAvailable, HouseConfiscation }, { PlayerPendingWithdrawal, HouseConfiscation }, { PlayerWithheld, HouseConfiscation } },
      true);
  add(tpl::Chargeback, "chargeback", { { PlayerAvailable, ProviderClearing }, { PlayerReceivable, ProviderClearing } });
  add(tpl::DebtWriteOff, "debt_write_off", { { HouseBadDebtExpense, PlayerReceivable } }, true);

  // poker
  add(tpl::WaitlistReserve, "waitlist_reserve", { { PlayerAvailable, PlayerInWaitlist } });
  add(tpl::WaitlistReturn, "waitlist_return", { { PlayerInWaitlist, PlayerAvailable } });
  add(tpl::BuyIn, "buy_in", { { PlayerAvailable, PlayerInPlay }, { PlayerInWaitlist, PlayerInPlay }, { PlayerInWaitlist, PlayerAvailable } });
  add(tpl::HandSettlement, "hand_settlement", { { PlayerInPlay, PlayerInPlay }, { PlayerInPlay, HouseRake }, { RakePointsIssuer, PlayerRakePoints } });
  add(tpl::Cashout, "cashout", { { PlayerInPlay, PlayerAvailable } });
  add(tpl::MaintenanceRestore, "maintenance_restore", { { PlayerInPlay, PlayerAvailable }, { PlayerInWaitlist, PlayerAvailable } });
  add(tpl::Rakeback, "rakeback", { { HouseRakebackExpense, PlayerAvailable }, { HouseRakebackExpense, PlayerInPlay } });
  add(tpl::HandSettlementNet,
      "hand_settlement_net",
      { { PlayerInPlay, PlayerInPlay }, { PlayerInPlay, HouseRake }, { RakePointsIssuer, PlayerRakePoints } });

  // tournaments
  add(tpl::TournamentRegister, "tournament_register", { { PlayerAvailable, TournamentPool }, { PlayerAvailable, HouseFeeIncome } });
  add(tpl::TournamentUnregister,
      "tournament_unregister",
      { { TournamentPool, PlayerAvailable }, { HouseFeeIncome, PlayerAvailable }, { PlayerInPlay, TournamentChipIssuer } });
  add(tpl::TournamentOverlay, "tournament_overlay", { { HouseOverlayExpense, TournamentPool } });
  add(tpl::TournamentPrize, "tournament_prize", { { TournamentPool, PlayerAvailable }, { HouseOverlayExpense, TournamentPool } });
  add(tpl::TournamentBuyIn,
      "tournament_buy_in",
      { { PlayerAvailable, TournamentPool },
        { PlayerAvailable, HouseFeeIncome },
        { PlayerInWaitlist, TournamentPool },
        { PlayerInWaitlist, HouseFeeIncome },
        { PlayerInWaitlist, PlayerAvailable },
        { TournamentChipIssuer, PlayerInPlay } });
  add(tpl::TournamentChips, "tournament_chips", { { TournamentChipIssuer, PlayerInPlay }, { PlayerInPlay, TournamentChipIssuer } });
  add(tpl::TournamentClose, "tournament_close", { { TournamentPool, HouseFeeIncome } });

  // casino
  add(tpl::CasinoBonusActivate,
      "casino_bonus_activate",
      { { HouseBonusExpense, PlayerBonusLocked }, { PlayerAvailable, PlayerRestricted }, { BonusWagerRequired, BonusWagerSource } });
  add(tpl::CasinoBet,
      "casino_bet",
      { { PlayerAvailable, CasinoAggregatorClearing },
        { PlayerRestricted, CasinoAggregatorClearing },
        { PlayerBonusLocked, CasinoAggregatorClearing },
        { BonusWagerSource, BonusWagered },
        { PlayerBonusLocked, PlayerAvailable },
        { PlayerBonusLocked, HouseBonusForfeit },
        { PlayerRestricted, PlayerAvailable },
        { PlayerBonusWinnings, CasinoAggregatorClearing } });
  add(tpl::CasinoWin,
      "casino_win",
      { { CasinoAggregatorClearing, PlayerAvailable },
        { CasinoAggregatorClearing, PlayerBonusLocked },
        { CasinoAggregatorClearing, HouseBonusForfeit },
        { CasinoAggregatorClearing, PlayerBonusWinnings },
        { BonusAllowance, BonusControlSource } });
  add(tpl::CasinoBonusEnd,
      "casino_bonus_end",
      { { PlayerBonusLocked, HouseBonusForfeit }, { PlayerRestricted, PlayerAvailable }, { PlayerBonusLocked, PlayerAvailable } });
  add(tpl::CasinoRollback,
      "casino_rollback",
      { { CasinoAggregatorClearing, PlayerAvailable },
        { PlayerAvailable, CasinoAggregatorClearing },
        { PlayerReceivable, CasinoAggregatorClearing },
        { CasinoAggregatorClearing, PlayerRestricted },
        { CasinoAggregatorClearing, PlayerBonusWinnings },
        { PlayerBonusWinnings, CasinoAggregatorClearing },
        { CasinoAggregatorClearing, HouseBonusForfeit },
        { HouseBonusForfeit, CasinoAggregatorClearing },
        { BonusAllowance, BonusControlSource } });
  add(tpl::CasinoDepositReserve, "casino_deposit_reserve", { { PlayerAvailable, PlayerRestricted } });
  add(tpl::CasinoDepositRelease, "casino_deposit_release", { { PlayerRestricted, PlayerAvailable } });
  add(tpl::CasinoWalletActivate,
      "casino_wallet_activate",
      { { PlayerRestricted, PlayerRestricted },
        { BonusControlSource, BonusAllowance },
        { BonusControlSource, BonusLiveSlot },
        { BonusControlSource, BonusLive } });
  add(tpl::CasinoWalletHold, "casino_wallet_hold", { { PlayerAvailable, PlayerBonusWinnings } });
  add(tpl::CasinoWalletSettle,
      "casino_wallet_settle",
      { { PlayerBonusWinnings, PlayerAvailable },
        { PlayerBonusWinnings, HouseBonusForfeit },
        { HouseBonusExpense, PlayerAvailable },
        { PlayerRestricted, PlayerAvailable },
        { BonusControlSource, BonusAllowance },
        { BonusAllowance, BonusControlSource },
        { BonusLiveSlot, BonusControlSource },
        { BonusLive, BonusControlSource } });

  // promotions and transfers
  add(tpl::PromoCredit, "promo_credit", { { HouseBonusExpense, PlayerAvailable }, { HouseBonusExpense, PlayerInPlay } });
  add(tpl::Compensation, "compensation", { { HouseCompensationExpense, PlayerAvailable } });
  add(tpl::Payroll, "payroll", { { HousePayrollExpense, PlayerAvailable }, { PlayerAvailable, HousePayrollExpense } });
  add(tpl::P2PTransfer, "p2p_transfer", { { PlayerAvailable, PlayerAvailable } });
  add(tpl::ManagedFloat, "managed_float", { { HouseManagedFloat, PlayerAvailable }, { PlayerAvailable, HouseManagedFloat } });

  // operational
  add(tpl::ManualAdjustment, "manual_adjustment", { { ManualAdjustment, PlayerAvailable }, { PlayerAvailable, ManualAdjustment } }, true);
  add(tpl::OpeningBalance,
      "opening_balance",
      { { MigrationOpening, PlayerAvailable },
        { MigrationOpening, PlayerInPlay },
        { MigrationOpening, PlayerInWaitlist },
        { MigrationOpening, PlayerPendingWithdrawal },
        { MigrationOpening, PlayerWithheld } });
  add(tpl::FxConversion, "fx_conversion", { { PlayerAvailable, FxPosition }, { FxPosition, PlayerAvailable } });
}

std::string sqlString(const std::string& s)
{
  std::string out = "'";
  for (char ch : s)
  {
    if (ch == '\'')
      out += "''"; // standard SQL: only the quote is doubled
    else
      out += ch;
  }
  return out + "'";
}

} // namespace

std::shared_ptr<Catalog> standardCatalog()
{
  auto c = std::make_shared<Catalog>();
  c->addOwnerKind({ owner::Player, "player", true });
  c->addOwnerKind({ owner::House, "house", false });
  c->addOwnerKind({ owner::External, "external", false });
  c->addOwnerKind({ owner::Pool, "pool", false });

  c->addRefKind({ ref::GameSession, "game_session" });
  c->addRefKind({ ref::QueueEntry, "queue_entry" });
  c->addRefKind({ ref::Competition, "competition" });
  c->addRefKind({ ref::Counterparty, "counterparty" });
  c->addRefKind({ ref::Campaign, "campaign" });
  c->addRefKind({ ref::Bonus, "bonus" });
  c->addRefKind({ ref::Shard, "shard" });
  c->addRefKind({ ref::Transaction, "transaction" });
  c->addRefKind({ ref::Country, "country" });

  c->addLinkKind({ link::PaymentTransaction, "payment_transaction" });
  c->addLinkKind({ link::PaymentTransactionState, "payment_transaction_state" });
  c->addLinkKind({ link::GameSession, "game_session" });
  c->addLinkKind({ link::GameRound, "game_round" });
  c->addLinkKind({ link::Competition, "competition" });
  c->addLinkKind({ link::AggregatorTx, "aggregator_tx" });
  c->addLinkKind({ link::ProviderTx, "provider_tx" });
  c->addLinkKind({ link::Bonus, "bonus" });
  c->addLinkKind({ link::RestoreRun, "restore_run" });
  c->addLinkKind({ link::Campaign, "campaign" });

  accountTypes(*c);
  templates(*c);
  c->addBalanceLink({ .name       = "rake_points",
                      .source     = acct::HouseRake,
                      .target     = acct::RakePointsIssuer,
                      .ratio      = kRakePointsPerMinor,
                      .targetBase = kRakePointsBase });
  return c;
}

std::string seedSql(const Catalog& c)
{
  std::ostringstream o;
  o << "-- Generated from ledger::chart::standardCatalog() (ledger/src/templates/chart.cpp). Do not edit by\n"
       "-- hand: a test fails when this file and the C++ catalog differ. Regenerate with ledger_seed_sql.\n\n"
       "-- migrate:up\n";
  for (const auto& [id, d] : c.ownerKinds())
  {
    o << "INSERT INTO ledger_owner_kind (id, code, has_owner_id) VALUES (" << id << ", " << sqlString(d.code) << ", " << (d.hasOwnerId ? "TRUE" : "FALSE")
      << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.refKinds())
  {
    o << "INSERT INTO ledger_ref_kind (id, code) VALUES (" << id << ", " << sqlString(d.code) << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.linkKinds())
  {
    o << "INSERT INTO ledger_link_kind (id, code) VALUES (" << id << ", " << sqlString(d.code) << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.accountTypes())
  {
    o << "INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (" << id << ", " << sqlString(d.code) << ", "
      << d.ownerKind << ", " << (d.refKind ? std::to_string(*d.refKind) : std::string("NULL")) << ", " << (d.allowNegative ? "TRUE" : "FALSE") << ", "
      << sqlString(d.notes) << ");\n";
  }
  o << "\n-- migrate:down\n"
       "DELETE FROM ledger_account_type;\n"
       "DELETE FROM ledger_link_kind;\n"
       "DELETE FROM ledger_ref_kind;\n"
       "DELETE FROM ledger_owner_kind;\n";
  return o.str();
}

namespace
{

std::string pascal(const std::string& code)
{
  std::string out;
  bool up = true;
  for (char ch : code)
  {
    if (ch == '_')
    {
      up = true;
      continue;
    }
    out += up ? static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) : ch;
    up = false;
  }
  return out;
}

std::string enumYaml(const std::string& name, const std::string& description, const std::map<std::uint32_t, std::string>& values)
{
  std::ostringstream o;
  o << "# Generated from ledger::chart::standardCatalog() (ledger/src/templates/chart.cpp). Do not edit by\n"
       "# hand: a test fails when this file and the C++ catalog differ. Regenerate with ledger_protocol_enums.\n"
    << "name: " << name << "\ntype: integer_enum\ndescription: >\n  " << description << "\nvalues:\n";
  for (const auto& [id, code] : values)
    o << "  - " << pascal(code) << ": " << id << "\n";
  return o.str();
}

} // namespace

std::string accountTypeEnumYaml(const Catalog& c)
{
  std::map<std::uint32_t, std::string> values;
  for (const auto& [id, d] : c.accountTypes())
    values[id] = d.code;
  return enumYaml("AccountType",
                  "The ledger's account types (its chart of accounts): what an account holds and who owns it. The numbers are the chart's ids.",
                  values);
}

std::string journalTemplateEnumYaml(const Catalog& c)
{
  std::map<std::uint32_t, std::string> values;
  for (const auto& [ref, d] : c.templates())
    values[ref.id] = d.code; // every version of a template keeps its code
  return enumYaml("JournalTemplate",
                  "The journal entry templates: the posting rule that produced an entry. The numbers are the chart's template ids.",
                  values);
}

TemplateRef tpl::v1(TemplateId id)
{
  return TemplateRef{ id, 1 };
}

AccountKey playerKey(AccountTypeId type, OwnerId player, Unit unit, std::string ref)
{
  return AccountKey{ type, player, unit, std::move(ref) };
}

AccountKey houseKey(AccountTypeId type, Unit unit, std::string ref)
{
  return AccountKey{ type, 0, unit, std::move(ref) };
}

} // namespace ledger::chart
