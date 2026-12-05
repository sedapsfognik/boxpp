#include "ledger/templates/chart.h"
#include "ledger/templates/other.h"

#include <algorithm>
#include <stdexcept>

namespace ledger::templates
{

using namespace chart;

namespace
{
AccountKey available(OwnerId p, Unit u)
{
  return playerKey(acct::PlayerAvailable, p, u);
}
AccountKey pool(Unit u, const std::string& t)
{
  return houseKey(acct::TournamentPool, u, t);
}
AccountKey feeIncome(Unit u)
{
  return houseKey(acct::HouseFeeIncome, u, "0");
}
AccountKey issuer(Unit chips, const std::string& t)
{
  return houseKey(acct::TournamentChipIssuer, chips, t);
}
AccountKey chipsInPlay(OwnerId p, Unit chips, const std::string& session)
{
  return playerKey(acct::PlayerInPlay, p, chips, session);
}
std::string orDefault(const std::string& key, std::string fallback)
{
  return key.empty() ? std::move(fallback) : key;
}

// Burns every chip of `held` (planner), closing it; nothing when it holds none.
void burnAll(JournalEntrySpec& s, const AccountKey& held, const AccountKey& iss)
{
  s.reads.push_back(held);
  s.reads.push_back(iss);
  s.plannerInput += "burn:" + held.toString();
  s.planner = [held, iss](const BalanceView& v)
  {
    Plan p;
    const Amount chips = v.balance(held);
    if (chips > 0)
    {
      p.transfers.push_back(TransferSpec{ held, iss, chips, std::nullopt });
      p.closeAfter.push_back(held);
    }
    return p;
  };
}

// Signed amount between a house account and the player's available money.
void signedTransfer(JournalEntrySpec& s, const AccountKey& house, const AccountKey& player, Amount signedAmount)
{
  if (signedAmount == 0)
    throw std::invalid_argument("amount must not be 0");
  if (signedAmount > 0)
  {
    s.transfers.push_back(TransferSpec{ house, player, signedAmount, std::nullopt });
  }
  else
  {
    s.transfers.push_back(TransferSpec{ player, house, -signedAmount, std::nullopt });
  }
}
} // namespace

namespace tournaments
{

JournalEntrySpec registerPlayer(const Meta& meta, OwnerId player, Unit unit, const std::string& t, Amount buyIn, Amount fee)
{
  auto s           = makeSpec(tpl::TournamentRegister, meta);
  s.idempotencyKey = "tournament:" + t + ":register:" + std::to_string(player);
  s.links.push_back(Link{ link::Competition, t });
  s.transfers.push_back(TransferSpec{ available(player, unit), pool(unit, t), buyIn, std::nullopt });
  if (fee > 0)
    s.transfers.push_back(TransferSpec{ available(player, unit), feeIncome(unit), fee, std::nullopt });
  return s;
}

JournalEntrySpec unregisterPlayer(const Meta& meta, OwnerId player, Unit unit, const std::string& t, Amount buyIn, Amount fee)
{
  auto s           = makeSpec(tpl::TournamentUnregister, meta);
  s.idempotencyKey = "tournament:" + t + ":unregister:" + std::to_string(player);
  s.links.push_back(Link{ link::Competition, t });
  s.transfers.push_back(TransferSpec{ pool(unit, t), available(player, unit), buyIn, std::nullopt });
  if (fee > 0)
    s.transfers.push_back(TransferSpec{ feeIncome(unit), available(player, unit), fee, std::nullopt });
  return s;
}

JournalEntrySpec overlay(const Meta& meta, Unit unit, const std::string& t, Amount amount)
{
  auto s           = makeSpec(tpl::TournamentOverlay, meta);
  s.idempotencyKey = "tournament:" + t + ":overlay";
  s.links.push_back(Link{ link::Competition, t });
  s.transfers.push_back(TransferSpec{ houseKey(acct::HouseOverlayExpense, unit), pool(unit, t), amount, std::nullopt });
  return s;
}

JournalEntrySpec awardPrize(const Meta& meta, OwnerId player, Unit unit, const std::string& t, Amount amount, bool lastPrize)
{
  auto s           = makeSpec(tpl::TournamentPrize, meta);
  s.idempotencyKey = "tournament:" + t + ":prize:" + std::to_string(player);
  s.links.push_back(Link{ link::Competition, t });
  s.transfers.push_back(TransferSpec{ pool(unit, t), available(player, unit), amount, std::nullopt });
  if (lastPrize)
    s.closeAfter.push_back(pool(unit, t));
  return s;
}

JournalEntrySpec buyIn(const Meta& meta, const BuyInArgs& a)
{
  auto s           = makeSpec(tpl::TournamentBuyIn, meta);
  s.idempotencyKey = orDefault(a.idempotencyKey, "tournament:" + a.tournamentId + ":buy_in:" + std::to_string(a.player));
  s.links.push_back(Link{ link::Competition, a.tournamentId });
  const AccountKey avail = available(a.player, a.unit);
  const AccountKey p     = pool(a.unit, a.tournamentId);
  const AccountKey fee   = feeIncome(a.unit);
  if (a.chips > 0)
  {
    s.transfers.push_back(
      TransferSpec{ issuer(a.chipUnit, a.tournamentId), chipsInPlay(a.player, a.chipUnit, a.session), a.chips, std::nullopt });
  }
  if (!a.entryId)
  {
    if (a.buyIn > 0)
      s.transfers.push_back(TransferSpec{ avail, p, a.buyIn, std::nullopt });
    if (a.fee > 0)
      s.transfers.push_back(TransferSpec{ avail, fee, a.fee, std::nullopt });
    return s; // moving nothing at all is Invalid (the engine says so)
  }
  // From the waitlist entry: it pays the buy-in, then the fee; available covers what it lacks and
  // gets what it holds beyond them. The entry closes.
  const AccountKey entry = playerKey(acct::PlayerInWaitlist, a.player, a.unit, *a.entryId);
  s.reads                = { entry, avail, p, fee };
  s.closeAfter           = { entry };
  s.plannerInput         = std::to_string(a.buyIn) + ";" + std::to_string(a.fee);
  s.planner              = [a, entry, avail, p, fee](const BalanceView& v)
  {
    if (!v.isOpen(entry))
      return Plan::rejected("waitlist entry: already closed");
    Amount held                 = v.balance(entry);
    const Amount buyInFromEntry = std::min(held, a.buyIn);
    held -= buyInFromEntry;
    const Amount feeFromEntry = std::min(held, a.fee);
    held -= feeFromEntry;
    Plan plan;
    plan.transfers.push_back(TransferSpec{ entry, p, buyInFromEntry, std::nullopt });
    plan.transfers.push_back(TransferSpec{ entry, fee, feeFromEntry, std::nullopt });
    plan.transfers.push_back(TransferSpec{ entry, avail, held, std::nullopt });
    plan.transfers.push_back(TransferSpec{ avail, p, a.buyIn - buyInFromEntry, std::nullopt });
    plan.transfers.push_back(TransferSpec{ avail, fee, a.fee - feeFromEntry, std::nullopt });
    return plan;
  };
  return s;
}

JournalEntrySpec
chips(const Meta& meta, OwnerId player, Unit chipUnit, const std::string& t, const std::string& session, Amount signedChips, std::string key)
{
  if (signedChips == 0)
    throw std::invalid_argument("chips must not be 0");
  auto s           = makeSpec(tpl::TournamentChips, meta);
  s.idempotencyKey = std::move(key);
  s.links.push_back(Link{ link::Competition, t });
  const AccountKey iss  = issuer(chipUnit, t);
  const AccountKey held = chipsInPlay(player, chipUnit, session);
  if (signedChips > 0)
    s.transfers.push_back(TransferSpec{ iss, held, signedChips, std::nullopt });
  else
    s.transfers.push_back(TransferSpec{ held, iss, -signedChips, std::nullopt });
  return s;
}

JournalEntrySpec burnChips(const Meta& meta, OwnerId player, Unit chipUnit, const std::string& t, const std::string& session, std::string key)
{
  auto s           = makeSpec(tpl::TournamentChips, meta);
  s.idempotencyKey = std::move(key);
  s.links.push_back(Link{ link::Competition, t });
  burnAll(s, chipsInPlay(player, chipUnit, session), issuer(chipUnit, t));
  return s;
}

JournalEntrySpec refund(const Meta& meta, const RefundArgs& a)
{
  auto s           = makeSpec(tpl::TournamentUnregister, meta);
  s.idempotencyKey = orDefault(a.idempotencyKey, "tournament:" + a.tournamentId + ":refund:" + std::to_string(a.player));
  s.links.push_back(Link{ link::Competition, a.tournamentId });
  if (a.buyIn > 0)
    s.transfers.push_back(TransferSpec{ pool(a.unit, a.tournamentId), available(a.player, a.unit), a.buyIn, std::nullopt });
  if (a.fee > 0)
    s.transfers.push_back(TransferSpec{ feeIncome(a.unit), available(a.player, a.unit), a.fee, std::nullopt });
  burnAll(s, chipsInPlay(a.player, a.chipUnit, a.session), issuer(a.chipUnit, a.tournamentId));
  return s;
}

JournalEntrySpec prize(const Meta& meta, const PrizeArgs& a)
{
  auto s           = makeSpec(tpl::TournamentPrize, meta);
  s.idempotencyKey = "tournament:" + a.tournamentId + ":prize:" + a.place;
  s.links.push_back(Link{ link::Competition, a.tournamentId });
  const AccountKey p       = pool(a.unit, a.tournamentId);
  const AccountKey overlay = houseKey(acct::HouseOverlayExpense, a.unit);
  const AccountKey winner  = available(a.player, a.unit);
  s.reads                  = { p, overlay, winner };
  s.plannerInput           = std::to_string(a.player) + ";" + std::to_string(a.amount);
  s.planner                = [p, overlay, winner, amount = a.amount](const BalanceView& v)
  {
    Plan plan; // the overlay first: the pool never goes below zero, not even inside the entry
    plan.transfers.push_back(TransferSpec{ overlay, p, std::max<Amount>(0, amount - v.balance(p)), std::nullopt });
    plan.transfers.push_back(TransferSpec{ p, winner, amount, std::nullopt });
    return plan;
  };
  return s;
}

JournalEntrySpec close(const Meta& meta, Unit unit, Unit chipUnit, const std::string& t)
{
  auto s           = makeSpec(tpl::TournamentClose, meta);
  s.idempotencyKey = "tournament:" + t + ":close";
  s.links.push_back(Link{ link::Competition, t });
  const AccountKey p   = pool(unit, t);
  const AccountKey fee = feeIncome(unit);
  const AccountKey iss = issuer(chipUnit, t);
  s.reads              = { p, fee, iss };
  s.closeAfter         = { p, iss };
  s.plannerInput       = "close";
  s.planner            = [p, fee](const BalanceView& v)
  {
    Plan plan;
    if (!v.isOpen(p))
      return plan; // already closed: nothing to do
    plan.transfers.push_back(TransferSpec{ p, fee, v.balance(p), std::nullopt });
    return plan;
  };
  return s;
}

} // namespace tournaments

namespace promo
{

JournalEntrySpec credit(const Meta& meta,
                        OwnerId player,
                        Unit unit,
                        const std::string& campaign,
                        Amount amount,
                        std::string key,
                        const std::optional<std::string>& tableId)
{
  auto s           = makeSpec(tpl::PromoCredit, meta);
  s.idempotencyKey = std::move(key);
  s.links.push_back(Link{ link::Campaign, campaign });
  if (tableId)
    s.links.push_back(Link{ link::GameSession, *tableId });
  const AccountKey to = tableId ? playerKey(acct::PlayerInPlay, player, unit, *tableId) : available(player, unit);
  s.transfers.push_back(TransferSpec{ houseKey(acct::HouseBonusExpense, unit, campaign), to, amount, std::nullopt });
  return s;
}

JournalEntrySpec compensation(const Meta& meta, OwnerId player, Unit unit, Amount amount, std::string key)
{
  auto s           = makeSpec(tpl::Compensation, meta);
  s.idempotencyKey = std::move(key);
  s.transfers.push_back(TransferSpec{ houseKey(acct::HouseCompensationExpense, unit), available(player, unit), amount, std::nullopt });
  return s;
}

JournalEntrySpec payroll(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string key)
{
  auto s           = makeSpec(tpl::Payroll, meta);
  s.idempotencyKey = std::move(key);
  signedTransfer(s, houseKey(acct::HousePayrollExpense, unit), available(player, unit), signedAmount);
  return s;
}

JournalEntrySpec p2pTransfer(const Meta& meta, OwnerId sender, OwnerId receiver, Unit unit, Amount amount, std::string key)
{
  auto s           = makeSpec(tpl::P2PTransfer, meta);
  s.idempotencyKey = std::move(key);
  s.transfers.push_back(TransferSpec{ available(sender, unit), available(receiver, unit), amount, std::nullopt });
  return s;
}

JournalEntrySpec managedFloat(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string key)
{
  auto s           = makeSpec(tpl::ManagedFloat, meta);
  s.idempotencyKey = std::move(key);
  signedTransfer(s, houseKey(acct::HouseManagedFloat, unit), available(player, unit), signedAmount);
  return s;
}

JournalEntrySpec managedFlush(const Meta& meta, OwnerId player, Unit unit, std::string key)
{
  auto s                 = makeSpec(tpl::ManagedFloat, meta);
  s.idempotencyKey       = std::move(key);
  const AccountKey avail = available(player, unit);
  const AccountKey flt   = houseKey(acct::HouseManagedFloat, unit);
  s.reads                = { avail, flt };
  s.plannerInput         = "flush";
  s.planner              = [avail, flt](const BalanceView& v)
  {
    Plan p;
    p.transfers.push_back(TransferSpec{ avail, flt, v.balance(avail), std::nullopt });
    return p;
  };
  return s;
}

} // namespace promo

namespace ops
{

JournalEntrySpec manualAdjustment(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string key)
{
  auto s           = makeSpec(tpl::ManualAdjustment, meta);
  s.idempotencyKey = std::move(key);
  signedTransfer(s, houseKey(acct::ManualAdjustment, unit), available(player, unit), signedAmount);
  return s;
}

JournalEntrySpec openingBalance(const Meta& meta, const AccountKey& account, Amount amount)
{
  auto s           = makeSpec(tpl::OpeningBalance, meta);
  s.idempotencyKey = "opening:" + account.toString();
  s.transfers.push_back(TransferSpec{ houseKey(acct::MigrationOpening, account.unit), account, amount, std::nullopt });
  return s;
}

JournalEntrySpec openingBalance(const Meta& meta, const AccountKey& account, Amount amount, std::string key)
{
  auto s           = openingBalance(meta, account, amount);
  s.idempotencyKey = std::move(key);
  return s;
}

} // namespace ops

namespace fx
{

JournalEntrySpec convert(const Meta& meta, const ConvertArgs& a)
{
  if (a.from == a.to)
    throw std::invalid_argument("a conversion needs two different units");
  auto s           = makeSpec(tpl::FxConversion, meta);
  s.idempotencyKey = a.idempotencyKey;
  s.transfers.push_back(TransferSpec{ available(a.player, a.from), houseKey(acct::FxPosition, a.from), a.fromAmount, std::nullopt });
  s.transfers.push_back(TransferSpec{ houseKey(acct::FxPosition, a.to), available(a.player, a.to), a.toAmount, std::nullopt });
  return s;
}

} // namespace fx

} // namespace ledger::templates
