#include "ledger/templates/casino.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <stdexcept>

namespace ledger::templates::casino
{

using namespace chart;

namespace
{

struct BonusKeys
{
  AccountKey locked, restricted, required, wagered, source;
};

BonusKeys bonusKeys(OwnerId player, Unit unit, const std::string& bonusId)
{
  Unit w = wagerUnit(unit);
  return BonusKeys{ playerKey(acct::PlayerBonusLocked, player, unit, bonusId),
                    playerKey(acct::PlayerRestricted, player, unit, bonusId),
                    playerKey(acct::BonusWagerRequired, player, w, bonusId),
                    playerKey(acct::BonusWagered, player, w, bonusId),
                    houseKey(acct::BonusWagerSource, w) };
}

AccountKey available(OwnerId p, Unit u)
{
  return playerKey(acct::PlayerAvailable, p, u);
}
AccountKey aggregator(const std::string& a, Unit u)
{
  return houseKey(acct::CasinoAggregatorClearing, u, a);
}
AccountKey forfeit(Unit u)
{
  return houseKey(acct::HouseBonusForfeit, u);
}

void linkRound(JournalEntrySpec& s, const std::string& roundId, const std::string& txId, const std::optional<std::string>& bonusId)
{
  s.idempotencyKey = "casino:" + txId;
  s.links.push_back(Link{ link::GameRound, roundId });
  s.links.push_back(Link{ link::AggregatorTx, txId });
  if (bonusId)
    s.links.push_back(Link{ link::Bonus, *bonusId });
}

} // namespace

Unit wagerUnit(Unit money)
{
  return Unit{ kWagerMoneyType, money.currency };
}

JournalEntrySpec bonusActivate(const Meta& meta, const ActivateArgs& a)
{
  if (a.bonusAmount <= 0)
    throw std::invalid_argument("bonus amount must be > 0");
  auto s           = makeSpec(tpl::CasinoBonusActivate, meta);
  s.idempotencyKey = "bonus:" + a.bonus.bonusId + ":activate";
  s.links.push_back(Link{ link::Bonus, a.bonus.bonusId });
  s.links.push_back(Link{ link::Campaign, a.campaign });
  auto k = bonusKeys(a.bonus.player, a.bonus.unit, a.bonus.bonusId);
  s.transfers.push_back(TransferSpec{ houseKey(acct::HouseBonusExpense, a.bonus.unit, a.campaign), k.locked, a.bonusAmount, std::nullopt });
  if (a.restrictedAmount > 0)
  {
    s.transfers.push_back(TransferSpec{ available(a.bonus.player, a.bonus.unit), k.restricted, a.restrictedAmount, std::nullopt });
  }
  if (a.wagerRequirement > 0)
  {
    s.transfers.push_back(TransferSpec{ k.required, k.source, a.wagerRequirement, std::nullopt });
  }
  return s;
}

JournalEntrySpec bet(const Meta& meta, const BetArgs& a)
{
  if (a.stake <= 0)
    throw std::invalid_argument("stake must be > 0");
  auto s = makeSpec(tpl::CasinoBet, meta);
  linkRound(s, a.roundId, a.aggregatorTxId, a.bonusId);
  const AccountKey avail    = available(a.player, a.unit);
  const AccountKey clearing = aggregator(a.aggregator, a.unit);
  s.plannerInput            = std::to_string(a.player) + ";" + a.aggregator + ";" + std::to_string(a.stake) + ";" + a.bonusId.value_or("") + ";" +
                   std::to_string(a.maxWageringBet) + ";" + std::to_string(a.completionCashoutCap);
  if (!a.bonusId)
  {
    s.transfers.push_back(TransferSpec{ avail, clearing, a.stake, std::nullopt });
    return s;
  }

  const BonusKeys k     = bonusKeys(a.player, a.unit, *a.bonusId);
  const AccountKey lost = forfeit(a.unit);
  s.reads               = { avail, clearing, k.locked, k.restricted, k.required, k.wagered, k.source, lost };
  s.planner             = [a, avail, clearing, k, lost](const BalanceView& v)
  {
    Plan p;
    const bool bonusLive      = v.isOpen(k.locked);
    const bool restrictedLive = v.isOpen(k.restricted);

    Amount rest          = a.stake;
    Amount fromAvailable = std::min(rest, std::max<Amount>(0, v.balance(avail)));
    rest -= fromAvailable;
    Amount fromRestricted = restrictedLive ? std::min(rest, v.balance(k.restricted)) : 0;
    rest -= fromRestricted;
    Amount fromBonus = 0;
    if (bonusLive)
    {
      fromBonus = rest; // more than the bonus holds → InsufficientFunds from the engine
    }
    else
    {
      fromAvailable += rest; // a dead bonus can't pay: the engine rejects if available is short
    }
    p.transfers.push_back(TransferSpec{ avail, clearing, fromAvailable, std::nullopt });
    p.transfers.push_back(TransferSpec{ k.restricted, clearing, fromRestricted, std::nullopt });
    p.transfers.push_back(TransferSpec{ k.locked, clearing, fromBonus, std::nullopt });
    if (!bonusLive)
      return p;

    // Wagering contribution: the bonus part of the stake, capped per bet (rule R8).
    Amount contribution = a.maxWageringBet > 0 ? std::min(fromBonus, a.maxWageringBet) : fromBonus;
    p.transfers.push_back(TransferSpec{ k.source, k.wagered, contribution, std::nullopt });

    // Completion (rule R3) under the same lock: requirement met by this very bet.
    const Amount requirement = -v.balance(k.required);
    const Amount before      = v.balance(k.wagered);
    if (requirement > 0 && before < requirement && before + contribution >= requirement)
    {
      Amount remaining = v.balance(k.locked) - fromBonus;
      Amount payout    = a.completionCashoutCap < 0 ? remaining : std::min(remaining, a.completionCashoutCap);
      p.transfers.push_back(TransferSpec{ k.locked, avail, payout, std::nullopt });
      p.transfers.push_back(TransferSpec{ k.locked, lost, remaining - payout, std::nullopt });
      if (restrictedLive)
      {
        p.transfers.push_back(TransferSpec{ k.restricted, avail, v.balance(k.restricted) - fromRestricted, std::nullopt });
        p.closeAfter.push_back(k.restricted);
      }
      p.closeAfter.push_back(k.locked);
    }
    return p;
  };
  return s;
}

JournalEntrySpec win(const Meta& meta, const WinArgs& a)
{
  if (a.realAmount < 0 || a.bonusAmount < 0)
    throw std::invalid_argument("win parts must be >= 0");
  if (a.realAmount + a.bonusAmount == 0)
    throw std::invalid_argument("a zero win moves no money; don't post it");
  if (a.bonusAmount > 0 && !a.bonusId)
    throw std::invalid_argument("a bonus part needs a bonus id");
  auto s = makeSpec(tpl::CasinoWin, meta);
  linkRound(s, a.roundId, a.aggregatorTxId, a.bonusId);
  const AccountKey avail    = available(a.player, a.unit);
  const AccountKey clearing = aggregator(a.aggregator, a.unit);
  if (a.realAmount > 0)
    s.transfers.push_back(TransferSpec{ clearing, avail, a.realAmount, std::nullopt });
  if (a.bonusAmount == 0)
    return s;

  const AccountKey locked = playerKey(acct::PlayerBonusLocked, a.player, a.unit, *a.bonusId);
  const AccountKey lost   = forfeit(a.unit);
  s.reads                 = { locked, lost, avail, clearing };
  s.plannerInput          = std::to_string(a.bonusAmount) + ";" + std::to_string(static_cast<int>(a.ifClosed)) + ";" + std::to_string(a.completedHeadroom);
  s.planner               = [a, locked, lost, avail, clearing](const BalanceView& v)
  {
    Plan p;
    if (v.isOpen(locked))
    {
      p.transfers.push_back(TransferSpec{ clearing, locked, a.bonusAmount, std::nullopt });
    }
    else if (a.ifClosed == ClosedBonusRoute::Completed)
    {
      Amount pay = a.completedHeadroom < 0 ? a.bonusAmount : std::min(a.bonusAmount, a.completedHeadroom);
      p.transfers.push_back(TransferSpec{ clearing, avail, pay, std::nullopt });
      p.transfers.push_back(TransferSpec{ clearing, lost, a.bonusAmount - pay, std::nullopt });
    }
    else
    {
      p.transfers.push_back(TransferSpec{ clearing, lost, a.bonusAmount, std::nullopt });
    }
    return p;
  };
  return s;
}

JournalEntrySpec bonusEnd(const Meta& meta, const BonusRef& bonus, const std::string& why)
{
  auto s           = makeSpec(tpl::CasinoBonusEnd, meta);
  s.idempotencyKey = "bonus:" + bonus.bonusId + ":end";
  s.links.push_back(Link{ link::Bonus, bonus.bonusId });
  const BonusKeys k      = bonusKeys(bonus.player, bonus.unit, bonus.bonusId);
  const AccountKey avail = available(bonus.player, bonus.unit);
  const AccountKey lost  = forfeit(bonus.unit);
  s.reads                = { k.locked, k.restricted, avail, lost };
  s.closeAfter           = { k.locked, k.restricted };
  s.plannerInput         = why;
  s.planner              = [k, avail, lost](const BalanceView& v)
  {
    if (!v.isOpen(k.locked))
      return Plan::rejected("bonus already ended");
    Plan p;
    p.transfers.push_back(TransferSpec{ k.locked, lost, v.balance(k.locked), std::nullopt });
    p.transfers.push_back(TransferSpec{ k.restricted, avail, v.balance(k.restricted), std::nullopt });
    if (p.transfers[0].amount == 0 && p.transfers[1].amount == 0)
    {
      return Plan::rejected("bonus holds no money; close its accounts instead");
    }
    return p;
  };
  return s;
}

} // namespace ledger::templates::casino
