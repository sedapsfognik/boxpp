#include "ledger/templates/Chart.hpp"

#include "AccountFlowValidator.hpp"
#include "AccountTypeDefValidator.hpp"
#include "BalanceLinkDefValidator.hpp"
#include "JournalTemplateRefValidator.hpp"
#include "LinkTypeDefValidator.hpp"
#include "MoneyConfigValidator.hpp"
#include "OwnerTypeDefValidator.hpp"
#include "RefTypeDefValidator.hpp"
#include "TemplateDefValidator.hpp"
#include "generated/cpp/enums/AccountStatus.hpp"
#include "generated/cpp/types/CatalogCode.hpp"
#include "generated/cpp/types/CatalogNotes.hpp"

#include <sstream>
#include <utility>

#include <initializer_list>

namespace ledger::chart
{

namespace
{

using ledger_api::CatalogCode;
using ledger_api::CatalogNotes;

// A chart code ("player_available") as its type; the error names the code.
Result<CatalogCode> codeOf(const char* code) noexcept
{
  const auto typed = made(CatalogCode::create(code));
  return typed.value ? typed : Result<CatalogCode>::fail(std::string(code) + ": " + typed.error);
}

Result<OwnerTypeDef> ownerType(const OwnerType id, const char* code, const bool hasOwnerId) noexcept
{
  const auto c = codeOf(code);
  if (!c.value)
  {
    return Result<OwnerTypeDef>::fail(c.error);
  }
  return made(OwnerTypeDefValidator::create({
    .id           = id,
    .code         = *c.value,
    .has_owner_id = hasOwnerId,
  }));
}

Result<RefTypeDef> refType(const RefType id, const char* code) noexcept
{
  const auto c = codeOf(code);
  if (!c.value)
  {
    return Result<RefTypeDef>::fail(c.error);
  }
  return made(RefTypeDefValidator::create({
    .id   = id,
    .code = *c.value,
  }));
}

Result<LinkTypeDef> linkType(const LinkType id, const char* code) noexcept
{
  const auto c = codeOf(code);
  if (!c.value)
  {
    return Result<LinkTypeDef>::fail(c.error);
  }
  return made(LinkTypeDefValidator::create({
    .id   = id,
    .code = *c.value,
  }));
}

void accountTypes(Catalog& c) noexcept
{
  using enum AccountType;
  const auto add = [&c](AccountType id, const char* code, OwnerType o, std::optional<RefType> r, bool neg, const char* notes) noexcept
  {
    const auto typeCode = codeOf(code);
    const auto words    = made(CatalogNotes::create(notes));
    if (!typeCode.value || !words.value)
    {
      c.addAccountType(Result<AccountTypeDef>::fail(typeCode.value ? std::string(code) + ": " + words.error : typeCode.error));
      return;
    }
    c.addAccountType(made(AccountTypeDefValidator::create({
      .id             = id,
      .code           = *typeCode.value,
      .owner_type_id  = o,
      .ref_type_id    = r,
      .allow_negative = neg,
      .notes          = *words.value,
    })));
  };

  // Player money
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
      RefType::PaymentTransaction,
      false,
      "Withdrawal declined by PRM: still the player's money, not playable or withdrawable. Terminal.");
  add(PlayerDepositHold,
      "player_deposit_hold",
      OwnerType::Player,
      RefType::PaymentTransaction,
      false,
      "Deposit received from the provider but held for PRM review.");
  add(PlayerBonusDeposit,
      "player_bonus_deposit",
      OwnerType::Player,
      RefType::Bonus,
      false,
      "The qualifying deposit a casino bonus locks: keyed by the deposit's uuid until the bonus activates, then by the bonus. "
      "Playable, not withdrawable.");
  add(PlayerDebt,
      "player_debt",
      OwnerType::Player,
      std::nullopt,
      true,
      "Player debt from a chargeback, a refund after credit or a casino rollback of spent money. Negative = owed. Deposits repay it first.");
  add(PlayerBonusWinnings,
      "player_bonus_winnings",
      OwnerType::Player,
      RefType::Bonus,
      false,
      "Real winnings held by a live casino bonus: the player's money, playable, not withdrawable until the bonus settles.");

  // Casino bonus counters, not money
  add(BonusAllowance,
      "bonus_allowance",
      OwnerType::Player,
      RefType::Bonus,
      false,
      "What a casino bonus may still pay into real money: its cash-out cap minus what it delivered (money type Allowance). "
      "Closed when the bonus is cancelled.");
  add(BonusControlSource,
      "bonus_control_source",
      OwnerType::House,
      std::nullopt,
      true,
      "Counterpart of bonus allowances and live-bonus slots (money types Allowance and BonusSlot).");
  add(BonusLiveSlot,
      "bonus_live_slot",
      OwnerType::Player,
      std::nullopt,
      false,
      "1 while the player has a live casino bonus in the currency (money type BonusSlot): one at a time per currency.");
  add(BonusLive, "bonus_live", OwnerType::Player, RefType::Bonus, false, "1 while this casino bonus is live (money type BonusSlot); closed when it settles.");
  add(PlayerRakePoints,
      "player_rake_points",
      OwnerType::Player,
      std::nullopt,
      false,
      "The player's participation rake, exact (a RakePoints money type: millionths of a minor unit). A counter, not money: the rake itself "
      "is in house_rake. Only grows; rakeback, deposit and referral bonuses read it and pay money rounded once.");
  add(HouseRakePointsIssuer,
      "house_rake_points_issuer",
      OwnerType::House,
      RefType::Shard,
      true,
      "Counterpart of rake attribution (a RakePoints money type): minus every point issued, i.e. minus house_rake x 1,000,000. Sharded.");

  // Tournaments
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
      "Issues a tournament's chips (money type TournamentChips): minus the chips in play. Must be 0 when the tournament closes.");

  // House income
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
      "Fees the house charges and keeps, other than rake (tournament fee, withdrawal fee, a closed pool's rest). Negative only after refunds.");
  add(HouseConfiscation, "house_confiscation", OwnerType::House, std::nullopt, false, "Money taken from players for good (FundsConfiscated).");
  add(HouseBonusForfeit,
      "house_bonus_forfeit",
      OwnerType::House,
      std::nullopt,
      false,
      "Bonus money the player loses: cancel, expiry, above the max-cashout cap, wins on a dead bonus.");

  // House expenses
  add(HouseBonusExpense, "house_bonus_expense", OwnerType::House, RefType::Campaign, true, "Every promotional credit, per campaign.");
  add(HouseRakebackExpense, "house_rakeback_expense", OwnerType::House, std::nullopt, true, "Rakeback returned to players.");
  add(HousePayrollExpense, "house_payroll_expense", OwnerType::House, std::nullopt, true, "Money paid to people for work, credited to their game balance.");
  add(HouseCompensationExpense, "house_compensation_expense", OwnerType::House, std::nullopt, true, "Money paid to make good a problem the house caused.");
  add(HouseOverlayExpense, "house_overlay_expense", OwnerType::House, std::nullopt, true, "Tournament overlay: the house tops up a guaranteed prize pool.");
  add(HousePspFeeExpense, "house_psp_fee_expense", OwnerType::House, RefType::Counterparty, true, "Payment-provider fees the house absorbs.");
  add(HouseBadDebtExpense, "house_bad_debt_expense", OwnerType::House, std::nullopt, true, "Player debt the house writes off.");
  add(HouseManagedFloat, "house_managed_float", OwnerType::House, std::nullopt, true, "Source and sink of money for house-managed players.");

  // Counterparties and operations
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
  add(HouseFxPosition,
      "house_fx_position",
      OwnerType::House,
      std::nullopt,
      true,
      "Open currency exposure from conversions, one per currency (its money config).");
  add(HouseManualAdjustment,
      "house_manual_adjustment",
      OwnerType::House,
      std::nullopt,
      true,
      "Counterpart of manual balance edits by staff (actor and comment mandatory).");
  add(HouseOpeningBalance,
      "house_opening_balance",
      OwnerType::House,
      std::nullopt,
      true,
      "Counterpart of balances that come from outside the ledger's history: cut-over openings, presaved balances, starting grants.");
}

void templates(Catalog& c) noexcept
{
  using enum AccountType;
  using F        = std::initializer_list<std::pair<AccountType, AccountType>>;
  const auto add = [&c](JournalTemplate id, const char* code, F flows, bool requiresActor = false) noexcept
  {
    const auto templateCode = codeOf(code);
    if (!templateCode.value)
    {
      c.addTemplate(Result<TemplateDef>::fail(templateCode.error));
      return;
    }
    std::vector<AccountFlow> allowed;
    allowed.reserve(flows.size());
    for (const auto& [from, to] : flows)
    {
      allowed.push_back(certain(AccountFlowValidator::create({
                                  .from_type_id = from,
                                  .to_type_id   = to,
                                }),
                                "a flow"));
    }
    c.addTemplate(made(TemplateDefValidator::create({
      .template_id      = id,
      .template_version = version1(),
      .code             = *templateCode.value,
      .flows            = std::move(allowed),
      .requires_actor   = requiresActor,
      .enabled          = true,
    })));
  };

  // payments
  add(JournalTemplate::DepositApproved,
      "deposit_approved",
      {{ProviderClearing, PlayerDebt}, {ProviderClearing, PlayerAvailable}, {HousePspFeeExpense, ProviderClearing}});
  add(JournalTemplate::DepositHeld, "deposit_held", {{ProviderClearing, PlayerDepositHold}});
  add(JournalTemplate::DepositReleased, "deposit_released", {{PlayerDepositHold, PlayerDebt}, {PlayerDepositHold, PlayerAvailable}});
  add(JournalTemplate::DepositRefunded, "deposit_refunded", {{PlayerDepositHold, ProviderClearing}});
  add(JournalTemplate::WithdrawalRequested, "withdrawal_requested", {{PlayerAvailable, PlayerPendingWithdrawal}, {PlayerAvailable, HouseBonusForfeit}});
  add(JournalTemplate::WithdrawalPaid,
      "withdrawal_paid",
      {{PlayerPendingWithdrawal, ProviderClearing}, {PlayerPendingWithdrawal, HouseFeeIncome}, {PlayerPendingWithdrawal, TaxPayable}});
  add(JournalTemplate::WithdrawalReturned, "withdrawal_returned", {{PlayerPendingWithdrawal, PlayerAvailable}});
  add(JournalTemplate::WithdrawalWithheld, "withdrawal_withheld", {{PlayerPendingWithdrawal, PlayerWithheld}});
  add(JournalTemplate::FundsConfiscated,
      "funds_confiscated",
      {{PlayerAvailable, HouseConfiscation}, {PlayerPendingWithdrawal, HouseConfiscation}, {PlayerWithheld, HouseConfiscation}},
      true);
  add(JournalTemplate::DepositChargedBack, "deposit_charged_back", {{PlayerAvailable, ProviderClearing}, {PlayerDebt, ProviderClearing}});
  add(JournalTemplate::DebtWrittenOff, "debt_written_off", {{HouseBadDebtExpense, PlayerDebt}}, true);

  // poker
  add(JournalTemplate::PokerWaitlistReserved, "poker_waitlist_reserved", {{PlayerAvailable, PlayerInWaitlist}});
  add(JournalTemplate::PokerWaitlistReturned, "poker_waitlist_returned", {{PlayerInWaitlist, PlayerAvailable}});
  add(JournalTemplate::PokerBoughtIn,
      "poker_bought_in",
      {{PlayerAvailable, PlayerInPlay}, {PlayerInWaitlist, PlayerInPlay}, {PlayerInWaitlist, PlayerAvailable}});
  add(JournalTemplate::PokerHandSettled,
      "poker_hand_settled",
      {{PlayerInPlay, PlayerInPlay}, {PlayerInPlay, HouseRake}, {HouseRakePointsIssuer, PlayerRakePoints}});
  add(JournalTemplate::PokerCashedOut, "poker_cashed_out", {{PlayerInPlay, PlayerAvailable}});
  add(JournalTemplate::PokerRestored, "poker_restored", {{PlayerInPlay, PlayerAvailable}, {PlayerInWaitlist, PlayerAvailable}});
  add(JournalTemplate::PokerRakebackPaid, "poker_rakeback_paid", {{HouseRakebackExpense, PlayerAvailable}, {HouseRakebackExpense, PlayerInPlay}});
  add(JournalTemplate::PokerHandNetsSettled,
      "poker_hand_nets_settled",
      {{PlayerInPlay, PlayerInPlay}, {PlayerInPlay, HouseRake}, {HouseRakePointsIssuer, PlayerRakePoints}});

  // tournaments
  add(JournalTemplate::TournamentRefunded,
      "tournament_refunded",
      {{TournamentPool, PlayerAvailable}, {HouseFeeIncome, PlayerAvailable}, {PlayerInPlay, TournamentChipIssuer}});
  add(JournalTemplate::TournamentPrizeAwarded, "tournament_prize_awarded", {{TournamentPool, PlayerAvailable}, {HouseOverlayExpense, TournamentPool}});
  add(JournalTemplate::TournamentBoughtIn,
      "tournament_bought_in",
      {{PlayerAvailable, TournamentPool},
       {PlayerAvailable, HouseFeeIncome},
       {PlayerInWaitlist, TournamentPool},
       {PlayerInWaitlist, HouseFeeIncome},
       {PlayerInWaitlist, PlayerAvailable},
       {TournamentChipIssuer, PlayerInPlay}});
  add(JournalTemplate::TournamentClosed, "tournament_closed", {{TournamentPool, HouseFeeIncome}});
  add(JournalTemplate::TournamentCashedOut, "tournament_cashed_out", {{PlayerInPlay, TournamentChipIssuer}});

  // casino
  add(JournalTemplate::CasinoBetPlaced,
      "casino_bet_placed",
      {{PlayerAvailable, CasinoAggregatorClearing}, {PlayerBonusDeposit, CasinoAggregatorClearing}, {PlayerBonusWinnings, CasinoAggregatorClearing}});
  add(JournalTemplate::CasinoWinPaid,
      "casino_win_paid",
      {{CasinoAggregatorClearing, PlayerAvailable},
       {CasinoAggregatorClearing, HouseBonusForfeit},
       {CasinoAggregatorClearing, PlayerBonusWinnings},
       {BonusAllowance, BonusControlSource}});
  add(JournalTemplate::CasinoRolledBack,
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
  add(JournalTemplate::CasinoDepositReserved, "casino_deposit_reserved", {{PlayerAvailable, PlayerBonusDeposit}});
  add(JournalTemplate::CasinoDepositReleased, "casino_deposit_released", {{PlayerBonusDeposit, PlayerAvailable}});
  add(JournalTemplate::CasinoBonusActivated,
      "casino_bonus_activated",
      {{PlayerBonusDeposit, PlayerBonusDeposit}, {BonusControlSource, BonusAllowance}, {BonusControlSource, BonusLiveSlot}, {BonusControlSource, BonusLive}});
  add(JournalTemplate::CasinoBonusWinHeld, "casino_bonus_win_held", {{PlayerAvailable, PlayerBonusWinnings}});
  add(JournalTemplate::CasinoBonusSettled,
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
  add(JournalTemplate::PromoCredited, "promo_credited", {{HouseBonusExpense, PlayerAvailable}, {HouseBonusExpense, PlayerInPlay}});
  add(JournalTemplate::CompensationPaid, "compensation_paid", {{HouseCompensationExpense, PlayerAvailable}});
  add(JournalTemplate::PayrollPaid, "payroll_paid", {{HousePayrollExpense, PlayerAvailable}, {PlayerAvailable, HousePayrollExpense}});
  add(JournalTemplate::P2pTransferred, "p2p_transferred", {{PlayerAvailable, PlayerAvailable}});
  add(JournalTemplate::ManagedToppedUp, "managed_topped_up", {{HouseManagedFloat, PlayerAvailable}});
  add(JournalTemplate::ManagedFlushed, "managed_flushed", {{PlayerAvailable, HouseManagedFloat}});
  add(JournalTemplate::BalanceAdjusted, "balance_adjusted", {{HouseManualAdjustment, PlayerAvailable}, {PlayerAvailable, HouseManualAdjustment}}, true);
  add(JournalTemplate::BalanceOpened,
      "balance_opened",
      {{HouseOpeningBalance, PlayerAvailable},
       {HouseOpeningBalance, PlayerInPlay},
       {HouseOpeningBalance, PlayerInWaitlist},
       {HouseOpeningBalance, PlayerPendingWithdrawal},
       {HouseOpeningBalance, PlayerWithheld}});
  add(JournalTemplate::CurrencyConverted, "currency_converted", {{PlayerAvailable, HouseFxPosition}, {HouseFxPosition, PlayerAvailable}});
}

std::string sqlString(const std::string& s) noexcept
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

std::shared_ptr<Catalog> standardCatalog() noexcept
{
  const auto c = std::make_shared<Catalog>();
  c->addOwnerType(ownerType(OwnerType::Player, "player", true));
  c->addOwnerType(ownerType(OwnerType::House, "house", false));
  c->addOwnerType(ownerType(OwnerType::External, "external", false));
  c->addOwnerType(ownerType(OwnerType::Pool, "pool", false));

  c->addRefType(refType(RefType::GameSession, "game_session"));
  c->addRefType(refType(RefType::QueueEntry, "queue_entry"));
  c->addRefType(refType(RefType::Competition, "competition"));
  c->addRefType(refType(RefType::Counterparty, "counterparty"));
  c->addRefType(refType(RefType::Campaign, "campaign"));
  c->addRefType(refType(RefType::Bonus, "bonus"));
  c->addRefType(refType(RefType::Shard, "shard"));
  c->addRefType(refType(RefType::PaymentTransaction, "payment_transaction"));
  c->addRefType(refType(RefType::Country, "country"));

  c->addLinkType(linkType(LinkType::PaymentTransaction, "payment_transaction"));
  c->addLinkType(linkType(LinkType::PaymentTransactionState, "payment_transaction_state"));
  c->addLinkType(linkType(LinkType::GameSession, "game_session"));
  c->addLinkType(linkType(LinkType::GameRound, "game_round"));
  c->addLinkType(linkType(LinkType::Competition, "competition"));
  c->addLinkType(linkType(LinkType::AggregatorTx, "aggregator_tx"));
  c->addLinkType(linkType(LinkType::ProviderTx, "provider_tx"));
  c->addLinkType(linkType(LinkType::Bonus, "bonus"));
  c->addLinkType(linkType(LinkType::RestoreRun, "restore_run"));
  c->addLinkType(linkType(LinkType::Campaign, "campaign"));
  c->addLinkType(linkType(LinkType::JournalEntry, "journal_entry"));

  accountTypes(*c);
  templates(*c);
  c->addBalanceLink(
    []() noexcept
    {
      const auto name  = codeOf("rake_points");
      const auto ratio = made(PositiveCents::create(kRakePointsPerMinor));
      if (!name.value || !ratio.value)
      {
        return Result<BalanceLinkDef>::fail(name.value ? ratio.error : name.error);
      }
      return made(BalanceLinkDefValidator::create({
        .name           = *name.value,
        .source_type_id = AccountType::HouseRake,
        .target_type_id = AccountType::HouseRakePointsIssuer,
        .ratio          = *ratio.value,
      }));
    }(),
    rakePointsMoneyConfig);
  return c;
}

namespace
{

// One catalog table's rows: every value of the enum, in the spec's order.
template<class E>
void enumRows(std::ostringstream& o, const char* table) noexcept
{
  for (const auto value : ledger_api::allValues<E>())
  {
    o << "INSERT INTO " << table << " (id, code) VALUES (" << std::to_string(ledger_api::toInt(value)) << ", " << sqlString(ledger_api::toStringStd(value))
      << ");\n";
  }
  o << "\n";
}

} // namespace

std::string enumCatalogSql() noexcept
{
  std::ostringstream o;
  o << "-- Generated from the YAML enums (protocol/spec/enums) by ledger::chart::enumCatalogSql()\n"
       "-- (ledger/src/templates/chart.cpp). Do not edit by hand: a test fails when this file and the enums\n"
       "-- differ. Regenerate with ledger_seed_sql --enums.\n\n"
       "-- migrate:up\n";
  enumRows<ledger_api::AccountStatus>(o, "ledger_account_status");
  enumRows<ledger_api::JournalTemplate>(o, "ledger_journal_template");
  enumRows<ledger_api::UpdateBalanceReason>(o, "ledger_reason");
  enumRows<ledger_api::MoneyType>(o, "ledger_money_type");
  enumRows<ledger_api::Currency>(o, "ledger_currency");
  o << "-- migrate:down\n"
       "DELETE FROM ledger_currency;\n"
       "DELETE FROM ledger_money_type;\n"
       "DELETE FROM ledger_reason;\n"
       "DELETE FROM ledger_journal_template;\n"
       "DELETE FROM ledger_account_status;\n";
  return o.str();
}

std::string chartNotesSql(const Catalog& c) noexcept
{
  std::ostringstream o;
  o << "-- Generated from ledger::chart::standardCatalog() (ledger/src/templates/chart.cpp) by\n"
       "-- ledger::chart::chartNotesSql(). Do not edit by hand: a test fails when this file and the C++ catalog\n"
       "-- differ. Regenerate with ledger_seed_sql --notes. Brings every account type's notes to the chart's\n"
       "-- words, in a database seeded with older ones (20261205100001 seeds the current words).\n\n"
       "-- migrate:up\n";
  for (const auto& [id, d] : c.accountTypes())
  {
    o << "UPDATE ledger_account_type SET notes = " << sqlString(d.notes().value()) << " WHERE id = " << std::to_string(ledger_api::toInt(id)) << ";\n";
  }
  o << "\n-- migrate:down\n"
       "-- The notes are documentation: rolling back keeps the current words.\n";
  return o.str();
}

std::string seedSql(const Catalog& c) noexcept
{
  std::ostringstream o;
  o << "-- Generated from ledger::chart::standardCatalog() (ledger/src/templates/chart.cpp). Do not edit by\n"
       "-- hand: a test fails when this file and the C++ catalog differ. Regenerate with ledger_seed_sql.\n\n"
       "-- migrate:up\n";
  for (const auto& [id, d] : c.ownerTypes())
  {
    o << "INSERT INTO ledger_owner_type (id, code, has_owner_id) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", " << sqlString(d.code().value())
      << ", " << (d.has_owner_id() ? "TRUE" : "FALSE") << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.refTypes())
  {
    o << "INSERT INTO ledger_ref_type (id, code) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", " << sqlString(d.code().value()) << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.linkTypes())
  {
    o << "INSERT INTO ledger_link_type (id, code) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", " << sqlString(d.code().value()) << ");\n";
  }
  o << "\n";
  for (const auto& [id, d] : c.accountTypes())
  {
    o << "INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (" << std::to_string(ledger_api::toInt(id))
      << ", " << sqlString(d.code().value()) << ", " << std::to_string(ledger_api::toInt(d.owner_type_id())) << ", "
      << (d.ref_type_id() ? std::to_string(ledger_api::toInt(*d.ref_type_id())) : std::string("NULL")) << ", " << (d.allow_negative() ? "TRUE" : "FALSE")
      << ", " << sqlString(d.notes().value()) << ");\n";
  }
  o << "\n-- migrate:down\n"
       "DELETE FROM ledger_account_type;\n"
       "DELETE FROM ledger_link_type;\n"
       "DELETE FROM ledger_ref_type;\n"
       "DELETE FROM ledger_owner_type;\n";
  return o.str();
}

std::optional<MoneyConfig> rakePointsMoneyConfig(const MoneyConfig& rakedMoneyConfig) noexcept
{
  const auto points = [&rakedMoneyConfig]() noexcept -> std::optional<MoneyType>
  {
    switch (rakedMoneyConfig.money_type_id())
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
        return std::nullopt; // the ledger's own money types are never raked
    }
  }();
  if (!points)
  {
    return std::nullopt;
  }
  return certain(MoneyConfigValidator::create({
                   .money_type_id = *points,
                   .currency_id   = rakedMoneyConfig.currency_id(),
                 }),
                 "a rake points money config");
}

TemplateVersion version1() noexcept
{
  const auto one = TemplateVersion::create(1);
  if (!one.value)
  {
    boxpp::fatal("template version 1: " + one.error.value_or("invalid"));
  }
  return *one.value;
}

JournalTemplateRef v1(const JournalTemplate id) noexcept
{
  return certain(JournalTemplateRefValidator::create({
                   .template_id      = id,
                   .template_version = version1(),
                 }),
                 "a template ref");
}

} // namespace ledger::chart
