#include "ledger/templates/casino.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <map>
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
  if (!a.bonusId && !a.partial)
  {
    s.transfers.push_back(TransferSpec{ avail, clearing, a.stake, std::nullopt });
    return s;
  }
  if (!a.bonusId)
  {
    s.reads        = { avail, clearing };
    s.plannerInput += ";partial";
    s.planner      = [avail, clearing, stake = a.stake](const BalanceView& v)
    {
      const Amount taken = std::min(stake, std::max<Amount>(0, v.balance(avail)));
      if (taken == 0)
        return Plan::rejected("no money for the stake");
      Plan p;
      p.transfers.push_back(TransferSpec{ avail, clearing, taken, std::nullopt });
      return p;
    };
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
  if (a.bonusAmount > 0 && !a.bonusId)
    throw std::invalid_argument("a bonus part needs a bonus id");
  auto s = makeSpec(tpl::CasinoWin, meta);
  linkRound(s, a.roundId, a.aggregatorTxId, a.bonusId);
  const AccountKey avail    = available(a.player, a.unit);
  const AccountKey clearing = aggregator(a.aggregator, a.unit);
  if (a.realAmount + a.bonusAmount == 0)
  {
    // A lost round: accepted, nothing moves (NothingToPost).
    s.reads        = { avail };
    s.plannerInput = "zero";
    s.planner      = [](const BalanceView&)
    {
      return Plan{};
    };
    return s;
  }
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

// --- Rollback ----------------------------------------------------------------------------------

std::vector<RolledBack> legsOf(const JournalEntryRecord& entry, const std::function<std::optional<AccountKey>(AccountId)>& keyOf)
{
  std::vector<RolledBack> legs;
  for (const auto& t : entry.transfers)
  {
    const auto from = keyOf(t.fromId);
    const auto to   = keyOf(t.toId);
    if (!from || !to)
      continue;
    if (to->type == acct::CasinoAggregatorClearing && from->type != acct::CasinoAggregatorClearing)
      legs.push_back(RolledBack{ from->type, -t.amount });
    else if (from->type == acct::CasinoAggregatorClearing && to->type != acct::CasinoAggregatorClearing)
      legs.push_back(RolledBack{ to->type, t.amount });
  }
  return legs;
}

namespace
{

enum class BonusState
{
  NotActive,
  Active,
  Completed,
  Cancelled
};

struct WalletKeys
{
  AccountKey restricted, winnings, allowance, allowanceSource, live, slot, slotSource;
};

WalletKeys walletKeys(OwnerId player, Unit unit, const std::string& bonusId)
{
  const Unit a = wallet::allowanceUnit(unit);
  const Unit s = wallet::slotUnit();
  return WalletKeys{ playerKey(acct::PlayerRestricted, player, unit, bonusId),
                     playerKey(acct::PlayerBonusWinnings, player, unit, bonusId),
                     playerKey(acct::BonusAllowance, player, a, bonusId),
                     houseKey(acct::BonusControlSource, a),
                     playerKey(acct::BonusLive, player, s, bonusId),
                     playerKey(acct::BonusLiveSlot, player, s),
                     houseKey(acct::BonusControlSource, s) };
}

void readWallet(JournalEntrySpec& s, const WalletKeys& k)
{
  for (const auto& key : { k.restricted, k.winnings, k.allowance, k.allowanceSource, k.live, k.slot, k.slotSource })
    s.reads.push_back(key);
}

BonusState stateOf(const BalanceView& v, const WalletKeys& k)
{
  if (!v.isOpen(k.live))
    return v.isOpen(k.allowance) ? BonusState::Completed : BonusState::Cancelled;
  return v.balance(k.live) == 1 ? BonusState::Active : BonusState::NotActive;
}

} // namespace

JournalEntrySpec rollback(const Meta& meta, const RollbackArgs& a)
{
  auto s = makeSpec(tpl::CasinoRollback, meta);
  linkRound(s, a.roundId, a.aggregatorTxId, a.bonusId);
  for (const auto& target : a.targetTxIds)
  {
    if (target != a.aggregatorTxId)
      s.links.push_back(Link{ link::AggregatorTx, target });
  }
  const AccountKey avail      = available(a.player, a.unit);
  const AccountKey receivable = playerKey(acct::PlayerReceivable, a.player, a.unit);
  const AccountKey clearing   = aggregator(a.aggregator, a.unit);
  const AccountKey lost       = forfeit(a.unit);
  s.reads                     = { avail, receivable, clearing, lost };
  std::optional<WalletKeys> k;
  if (a.bonusId)
  {
    k = walletKeys(a.player, a.unit, *a.bonusId);
    readWallet(s, *k);
  }

  std::map<AccountTypeId, Amount> stakes, wins; // positive amounts per player-side account type
  for (const auto& leg : a.legs)
  {
    (leg.toPlayer < 0 ? stakes : wins)[leg.account] += leg.toPlayer < 0 ? -leg.toPlayer : leg.toPlayer;
    s.plannerInput += std::to_string(leg.account) + ":" + std::to_string(leg.toPlayer) + ";";
  }

  s.planner = [stakes, wins, k, avail, receivable, clearing, lost](const BalanceView& v)
  {
    auto amount = [](const std::map<AccountTypeId, Amount>& m, AccountTypeId t)
    {
      auto it = m.find(t);
      return it == m.end() ? Amount{ 0 } : it->second;
    };
    for (const auto* m : { &stakes, &wins })
    {
      for (const auto& [type, x] : *m)
      {
        const bool known = type == acct::PlayerAvailable || type == acct::HouseBonusForfeit ||
                           ((type == acct::PlayerRestricted || type == acct::PlayerBonusWinnings) && m == &stakes) ||
                           (type == acct::PlayerBonusWinnings && m == &wins);
        if (!known)
          return Plan::rejected("a target moved money this rollback can't return (account type " + std::to_string(type) + "): reverse it instead");
      }
    }
    const bool walletLegs = amount(stakes, acct::PlayerRestricted) + amount(stakes, acct::PlayerBonusWinnings) + amount(wins, acct::PlayerBonusWinnings) > 0;
    if (walletLegs && !k)
      return Plan::rejected("the targets belong to a casino bonus: name it");
    const BonusState state = k ? stateOf(v, *k) : BonusState::NotActive;
    if (walletLegs && state == BonusState::NotActive)
      return Plan::rejected("the bonus is not active");

    Plan p;
    Amount toAvailable = amount(stakes, acct::PlayerAvailable) - amount(wins, acct::PlayerAvailable);
    if (const Amount x = amount(stakes, acct::PlayerRestricted); x > 0)
    {
      if (state == BonusState::Active)
        p.transfers.push_back(TransferSpec{ clearing, k->restricted, x, std::nullopt });
      else
        toAvailable += x; // the bonus settled: principal comes back free
    }
    if (const Amount x = amount(stakes, acct::PlayerBonusWinnings); x > 0)
    {
      if (state == BonusState::Active)
      {
        p.transfers.push_back(TransferSpec{ clearing, k->winnings, x, std::nullopt });
      }
      else
      {
        const Amount paid = state == BonusState::Completed ? std::min(x, v.balance(k->allowance)) : 0;
        toAvailable += paid;
        p.transfers.push_back(TransferSpec{ k->allowance, k->allowanceSource, paid, std::nullopt });
        p.transfers.push_back(TransferSpec{ clearing, lost, x - paid, std::nullopt });
      }
    }
    if (const Amount x = amount(wins, acct::PlayerBonusWinnings); x > 0)
    {
      if (state == BonusState::Completed)
        return Plan::rejected("the win was settled with a completed bonus: needs review");
      p.transfers.push_back(TransferSpec{ state == BonusState::Active ? k->winnings : lost, clearing, x, std::nullopt });
    }
    p.transfers.push_back(TransferSpec{ lost, clearing, amount(wins, acct::HouseBonusForfeit), std::nullopt });

    if (toAvailable > 0)
    {
      p.transfers.push_back(TransferSpec{ clearing, avail, toAvailable, std::nullopt });
    }
    else if (toAvailable < 0)
    {
      const Amount owed  = -toAvailable;
      const Amount taken = std::min(owed, std::max<Amount>(0, v.balance(avail)));
      p.transfers.push_back(TransferSpec{ avail, clearing, taken, std::nullopt });
      p.transfers.push_back(TransferSpec{ receivable, clearing, owed - taken, std::nullopt });
    }
    return p;
  };
  return s;
}

// --- Bonus wallet v2 ---------------------------------------------------------------------------

namespace wallet
{

Unit allowanceUnit(Unit money)
{
  return Unit{ kAllowanceMoneyType, money.currency };
}

Unit slotUnit()
{
  return Unit{ kSlotMoneyType, 0 };
}

JournalEntrySpec reserveDeposit(const Meta& meta, OwnerId player, Unit unit, const std::string& depositUuid, Amount amount)
{
  auto s           = makeSpec(tpl::CasinoDepositReserve, meta);
  s.idempotencyKey = "casino-deposit:" + depositUuid + ":reserve";
  s.links.push_back(Link{ link::PaymentTransaction, depositUuid });
  s.transfers.push_back(TransferSpec{ available(player, unit), playerKey(acct::PlayerRestricted, player, unit, depositUuid), amount, std::nullopt });
  return s;
}

JournalEntrySpec releaseDeposit(const Meta& meta, OwnerId player, Unit unit, const std::string& depositUuid)
{
  auto s           = makeSpec(tpl::CasinoDepositRelease, meta);
  s.idempotencyKey = "casino-deposit:" + depositUuid + ":release";
  s.links.push_back(Link{ link::PaymentTransaction, depositUuid });
  const AccountKey reserved = playerKey(acct::PlayerRestricted, player, unit, depositUuid);
  const AccountKey avail    = available(player, unit);
  s.reads                   = { reserved, avail };
  s.closeAfter              = { reserved };
  s.plannerInput            = "release";
  s.planner                 = [reserved, avail](const BalanceView& v)
  {
    if (!v.isOpen(reserved))
      return Plan::rejected("the deposit's reservation is already used by a bonus or released");
    Plan p;
    p.transfers.push_back(TransferSpec{ reserved, avail, v.balance(reserved), std::nullopt });
    return p;
  };
  return s;
}

JournalEntrySpec activate(const Meta& meta, const ActivateArgs& a)
{
  auto s           = makeSpec(tpl::CasinoWalletActivate, meta);
  s.idempotencyKey = "wallet:" + a.owner.bonusId + ":activate";
  s.links.push_back(Link{ link::Bonus, a.owner.bonusId });
  const WalletKeys k = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  readWallet(s, k);
  s.transfers.push_back(TransferSpec{ k.slotSource, k.slot, 1, std::nullopt });
  s.transfers.push_back(TransferSpec{ k.slotSource, k.live, 1, std::nullopt });
  if (a.cashoutCap > 0)
    s.transfers.push_back(TransferSpec{ k.allowanceSource, k.allowance, a.cashoutCap, std::nullopt });
  std::optional<AccountKey> deposit;
  if (a.depositUuid)
  {
    deposit = playerKey(acct::PlayerRestricted, a.owner.player, a.owner.unit, *a.depositUuid);
    s.reads.push_back(*deposit);
    s.closeAfter.push_back(*deposit);
    s.links.push_back(Link{ link::PaymentTransaction, *a.depositUuid });
  }
  s.plannerInput = a.depositUuid.value_or("");
  s.planner      = [k, deposit](const BalanceView& v)
  {
    if (!v.isOpen(k.live))
      return Plan::rejected("the bonus already settled");
    if (v.balance(k.slot) > 0)
      return Plan::rejected("another casino bonus of the player is live");
    Plan p;
    if (deposit)
    {
      if (!v.isOpen(*deposit))
        return Plan::rejected("the deposit's reservation was released or used by another bonus");
      p.transfers.push_back(TransferSpec{ *deposit, k.restricted, v.balance(*deposit), std::nullopt });
    }
    return p;
  };
  return s;
}

JournalEntrySpec stake(const Meta& meta, const StakeArgs& a)
{
  auto s = makeSpec(tpl::CasinoBet, meta);
  linkRound(s, a.roundId, a.aggregatorTxId, a.owner.bonusId);
  const WalletKeys k        = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  const AccountKey avail    = available(a.owner.player, a.owner.unit);
  const AccountKey clearing = aggregator(a.aggregator, a.owner.unit);
  readWallet(s, k);
  s.reads.push_back(avail);
  s.reads.push_back(clearing);
  s.plannerInput = std::to_string(a.stake) + (a.partial ? ";partial" : "");
  s.planner      = [a, k, avail, clearing](const BalanceView& v)
  {
    if (stateOf(v, k) != BonusState::Active)
      return Plan::rejected("the bonus is not active");
    const Amount principal = v.balance(k.restricted);
    const Amount free      = std::max<Amount>(0, v.balance(avail));
    const Amount held      = v.balance(k.winnings);
    const Amount wanted    = a.partial ? std::min(a.stake, principal + free + held) : a.stake;
    if (wanted == 0)
      return Plan::rejected("no money for the stake");
    Amount rest              = wanted;
    const Amount fromPrinc   = std::min(rest, principal);
    rest -= fromPrinc;
    const Amount fromFree    = std::min(rest, free);
    rest -= fromFree;
    const Amount fromHeld    = std::min(rest, held);
    rest -= fromHeld;
    Plan p;
    p.transfers.push_back(TransferSpec{ k.restricted, clearing, fromPrinc, std::nullopt });
    p.transfers.push_back(TransferSpec{ avail, clearing, fromFree + rest, std::nullopt }); // short: the engine refuses
    p.transfers.push_back(TransferSpec{ k.winnings, clearing, fromHeld, std::nullopt });
    return p;
  };
  return s;
}

JournalEntrySpec win(const Meta& meta, const WinArgs& a)
{
  auto s = makeSpec(tpl::CasinoWin, meta);
  linkRound(s, a.roundId, a.aggregatorTxId, a.owner.bonusId);
  const WalletKeys k        = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  const AccountKey avail    = available(a.owner.player, a.owner.unit);
  const AccountKey clearing = aggregator(a.aggregator, a.owner.unit);
  const AccountKey lost     = forfeit(a.owner.unit);
  readWallet(s, k);
  s.reads.push_back(avail);
  s.reads.push_back(clearing);
  s.reads.push_back(lost);
  s.plannerInput = std::to_string(a.amount);
  s.planner      = [amount = a.amount, k, avail, clearing, lost](const BalanceView& v)
  {
    Plan p;
    switch (stateOf(v, k))
    {
      case BonusState::NotActive:
        return Plan::rejected("the bonus is not active");
      case BonusState::Active:
        p.transfers.push_back(TransferSpec{ clearing, k.winnings, amount, std::nullopt });
        break;
      case BonusState::Completed:
      {
        const Amount paid = std::min(amount, v.balance(k.allowance));
        p.transfers.push_back(TransferSpec{ clearing, avail, paid, std::nullopt });
        p.transfers.push_back(TransferSpec{ k.allowance, k.allowanceSource, paid, std::nullopt });
        p.transfers.push_back(TransferSpec{ clearing, lost, amount - paid, std::nullopt });
        break;
      }
      case BonusState::Cancelled:
        p.transfers.push_back(TransferSpec{ clearing, lost, amount, std::nullopt });
        break;
    }
    return p;
  };
  return s;
}

JournalEntrySpec hold(const Meta& meta, const Owner& owner, Amount amount, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::CasinoWalletHold, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  s.links.push_back(Link{ link::Bonus, owner.bonusId });
  const WalletKeys k = walletKeys(owner.player, owner.unit, owner.bonusId);
  readWallet(s, k);
  s.transfers.push_back(TransferSpec{ available(owner.player, owner.unit), k.winnings, amount, std::nullopt });
  s.plannerInput = "hold";
  s.planner      = [k](const BalanceView& v)
  {
    if (stateOf(v, k) != BonusState::Active)
      return Plan::rejected("the bonus is not active");
    return Plan{};
  };
  return s;
}

JournalEntrySpec settle(const Meta& meta, const SettleArgs& a)
{
  auto s           = makeSpec(tpl::CasinoWalletSettle, meta);
  s.idempotencyKey = "wallet:" + a.owner.bonusId + ":settle:" + a.externalId;
  s.links.push_back(Link{ link::Bonus, a.owner.bonusId });
  s.links.push_back(Link{ link::Campaign, a.campaign });
  const WalletKeys k       = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  const AccountKey avail   = available(a.owner.player, a.owner.unit);
  const AccountKey lost    = forfeit(a.owner.unit);
  const AccountKey expense = houseKey(acct::HouseBonusExpense, a.owner.unit, a.campaign);
  readWallet(s, k);
  s.reads.push_back(avail);
  s.reads.push_back(lost);
  s.reads.push_back(expense);
  s.plannerInput = std::to_string(a.bonusBalance) + ";" + (a.completed ? "completed" : "cancelled") + ";" +
                   (a.cashoutCap ? std::to_string(*a.cashoutCap) : "");
  s.planner = [a, k, avail, lost, expense](const BalanceView& v)
  {
    Plan p;
    const BonusState state = stateOf(v, k);
    if (state == BonusState::NotActive)
      return Plan::rejected("the bonus is not active");
    if (state == BonusState::Cancelled || (state == BonusState::Completed && !a.completed))
      return p; // a late settle of a cancelled bonus pays nothing
    if (state == BonusState::Completed)
    {
      const Amount paid = std::min(a.bonusBalance, v.balance(k.allowance));
      p.transfers.push_back(TransferSpec{ expense, avail, paid, std::nullopt });
      p.transfers.push_back(TransferSpec{ k.allowance, k.allowanceSource, paid, std::nullopt });
      return p;
    }

    // Live: this settle ends it.
    const Amount held      = v.balance(k.winnings);
    const Amount principal = v.balance(k.restricted);
    Amount allowance       = v.balance(k.allowance);
    p.transfers.push_back(TransferSpec{ k.restricted, avail, principal, std::nullopt });
    p.transfers.push_back(TransferSpec{ k.live, k.slotSource, 1, std::nullopt });
    p.transfers.push_back(TransferSpec{ k.slot, k.slotSource, 1, std::nullopt });
    p.closeAfter = { k.winnings, k.restricted, k.live };
    if (!a.completed)
    {
      p.transfers.push_back(TransferSpec{ k.winnings, lost, held, std::nullopt });
      p.transfers.push_back(TransferSpec{ k.allowance, k.allowanceSource, allowance, std::nullopt });
      p.closeAfter.push_back(k.allowance);
      return p;
    }
    if (a.cashoutCap && *a.cashoutCap > 0)
    {
      p.transfers.push_back(TransferSpec{ k.allowanceSource, k.allowance, *a.cashoutCap, std::nullopt });
      allowance += *a.cashoutCap;
    }
    const Amount released     = std::min(held + a.bonusBalance, allowance);
    const Amount realReleased = std::min(held, released);
    const Amount bonusCredit  = released - realReleased;
    p.transfers.push_back(TransferSpec{ k.winnings, avail, realReleased, std::nullopt });
    p.transfers.push_back(TransferSpec{ k.winnings, lost, held - realReleased, std::nullopt });
    p.transfers.push_back(TransferSpec{ expense, avail, bonusCredit, std::nullopt });
    p.transfers.push_back(TransferSpec{ k.allowance, k.allowanceSource, released, std::nullopt });
    return p;
  };
  return s;
}

} // namespace wallet

} // namespace ledger::templates::casino
