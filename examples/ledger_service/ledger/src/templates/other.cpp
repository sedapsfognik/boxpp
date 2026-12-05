#include "ledger/templates/chart.h"
#include "ledger/templates/other.h"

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

} // namespace tournaments

namespace promo
{

JournalEntrySpec credit(const Meta& meta, OwnerId player, Unit unit, const std::string& campaign, Amount amount, std::string key)
{
  auto s           = makeSpec(tpl::PromoCredit, meta);
  s.idempotencyKey = std::move(key);
  s.links.push_back(Link{ link::Campaign, campaign });
  s.transfers.push_back(TransferSpec{ houseKey(acct::HouseBonusExpense, unit, campaign), available(player, unit), amount, std::nullopt });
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

} // namespace ops

} // namespace ledger::templates
