#include "ledger/templates/casino.h"

#include "generated/cpp/enums/CasinoBonusState.hpp"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <map>

namespace ledger::templates::casino
{

using namespace chart;

namespace
{

using R = Result<JournalEntrySpec>;

struct BonusKeys
{
  AccountKey locked, restricted, required, wagered, source;
};

BonusKeys bonusKeys(OwnerId player, Unit unit, const std::string& bonusId)
{
  const Unit w = wagerUnit(unit);
  return BonusKeys{
    .locked     = playerKey(AccountType::PlayerBonusLocked, player, unit, bonusId),
    .restricted = playerKey(AccountType::PlayerRestricted, player, unit, bonusId),
    .required   = playerKey(AccountType::BonusWagerRequired, player, w, bonusId),
    .wagered    = playerKey(AccountType::BonusWagered, player, w, bonusId),
    .source     = houseKey(AccountType::BonusWagerSource, w),
  };
}

AccountKey available(OwnerId p, Unit u)
{
  return playerKey(AccountType::PlayerAvailable, p, u);
}
AccountKey aggregator(const std::string& a, Unit u)
{
  return houseKey(AccountType::CasinoAggregatorClearing, u, a);
}
AccountKey forfeit(Unit u)
{
  return houseKey(AccountType::HouseBonusForfeit, u);
}

TransferSpec move(const AccountKey& from, const AccountKey& to, Amount amount)
{
  return TransferSpec{
    .from     = from,
    .to       = to,
    .amount   = amount,
    .groupRef = std::nullopt,
  };
}

Link link(LinkType type, const std::string& ref)
{
  return Link{
    .type = type,
    .ref  = ref,
  };
}

// A round's callback: its key and links.
std::string roundKey(const std::string& txId)
{
  return "casino:" + txId;
}
std::vector<Link> roundLinks(const std::string& roundId, const std::string& txId, const std::optional<std::string>& bonusId)
{
  return bonusId ? std::vector<Link>{link(LinkType::GameRound, roundId), link(LinkType::AggregatorTx, txId), link(LinkType::Bonus, *bonusId)}
                 : std::vector<Link>{link(LinkType::GameRound, roundId), link(LinkType::AggregatorTx, txId)};
}

} // namespace

Unit wagerUnit(Unit money)
{
  return Unit{
    .moneyType = MoneyType::Wager,
    .currency  = money.currency,
  };
}

R bonusActivate(const Meta& meta, const ActivateArgs& a)
{
  if (a.bonusAmount.amount <= 0)
  {
    return R::fail("bonus amount must be > 0");
  }
  if (!allIn(a.bonus.unit, {a.bonusAmount, a.restrictedAmount}))
  {
    return R::fail("the bonus's amounts must be in its money type and currency");
  }
  const BonusKeys k    = bonusKeys(a.bonus.player, a.bonus.unit, a.bonus.bonusId);
  const auto transfers = [&]
  {
    std::vector<TransferSpec> t{move(houseKey(AccountType::HouseBonusExpense, a.bonus.unit, a.campaign), k.locked, a.bonusAmount.amount)};
    if (a.restrictedAmount && a.restrictedAmount->amount > 0)
    {
      t.push_back(move(available(a.bonus.player, a.bonus.unit), k.restricted, a.restrictedAmount->amount));
    }
    if (a.wagerRequirement > 0)
    {
      t.push_back(move(k.required, k.source, a.wagerRequirement));
    }
    return t;
  }();
  return R::of(spec(JournalTemplate::CasinoBonusActivate,
                    meta,
                    {
                      .idempotencyKey = "bonus:" + a.bonus.bonusId + ":activate",
                      .links          = {link(LinkType::Bonus, a.bonus.bonusId), link(LinkType::Campaign, a.campaign)},
                      .transfers      = transfers,
                    }));
}

R bet(const Meta& meta, const BetArgs& a)
{
  const Unit unit          = a.stake.unit;
  const Amount stakeAmount = a.stake.amount;
  if (stakeAmount <= 0)
  {
    return R::fail("stake must be > 0");
  }
  const AccountKey avail    = available(a.player, unit);
  const AccountKey clearing = aggregator(a.aggregator, unit);
  const std::string input   = std::to_string(a.player) + ";" + a.aggregator + ";" + std::to_string(stakeAmount) + ";" + a.bonusId.value_or("") + ";" +
                            std::to_string(a.maxWageringBet) + ";" + std::to_string(a.completionCashoutCap);
  const auto key   = roundKey(a.aggregatorTxId);
  const auto links = roundLinks(a.roundId, a.aggregatorTxId, a.bonusId);
  if (!a.bonusId && !a.partial)
  {
    return R::of(spec(JournalTemplate::CasinoBet,
                      meta,
                      {
                        .idempotencyKey = key,
                        .links          = links,
                        .transfers      = {move(avail, clearing, stakeAmount)},
                        .plannerInput   = input,
                      }));
  }
  if (!a.bonusId)
  {
    return R::of(spec(JournalTemplate::CasinoBet,
                      meta,
                      {
                        .idempotencyKey = key,
                        .links          = links,
                        .reads          = {avail, clearing},
                        .planner =
                          [avail, clearing, stake = stakeAmount](const BalanceView& v)
                        {
                          const Amount taken = std::min(stake, std::max<Amount>(0, v.balance(avail)));
                          return taken == 0 ? Plan::rejected("no money for the stake") : Plan{.transfers = {move(avail, clearing, taken)}};
                        },
                        .plannerInput = input + ";partial",
                      }));
  }

  const BonusKeys k     = bonusKeys(a.player, unit, *a.bonusId);
  const AccountKey lost = forfeit(unit);
  const auto planner    = [a, stakeAmount, avail, clearing, k, lost](const BalanceView& v)
  {
    const bool bonusLive      = v.isOpen(k.locked);
    const bool restrictedLive = v.isOpen(k.restricted);

    const Amount availFirst     = std::min(stakeAmount, std::max<Amount>(0, v.balance(avail)));
    const Amount fromRestricted = restrictedLive ? std::min(stakeAmount - availFirst, v.balance(k.restricted)) : 0;
    const Amount rest           = stakeAmount - availFirst - fromRestricted;
    // A live bonus pays the rest (more than it holds is InsufficientFunds from the engine); a dead
    // bonus can't pay, so available does, and the engine rejects if it is short.
    const Amount fromBonus     = bonusLive ? rest : 0;
    const Amount fromAvailable = bonusLive ? availFirst : availFirst + rest;
    Plan p{.transfers = {move(avail, clearing, fromAvailable), move(k.restricted, clearing, fromRestricted), move(k.locked, clearing, fromBonus)}};
    if (!bonusLive)
    {
      return p;
    }

    // Wagering contribution: the bonus part of the stake, capped per bet (rule R8).
    const Amount contribution = a.maxWageringBet > 0 ? std::min(fromBonus, a.maxWageringBet) : fromBonus;
    p.transfers.push_back(move(k.source, k.wagered, contribution));

    // Completion (rule R3) under the same lock: requirement met by this very bet.
    const Amount requirement = -v.balance(k.required);
    const Amount before      = v.balance(k.wagered);
    if (requirement > 0 && before < requirement && before + contribution >= requirement)
    {
      const Amount remaining = v.balance(k.locked) - fromBonus;
      const Amount payout    = a.completionCashoutCap < 0 ? remaining : std::min(remaining, a.completionCashoutCap);
      p.transfers.push_back(move(k.locked, avail, payout));
      p.transfers.push_back(move(k.locked, lost, remaining - payout));
      if (restrictedLive)
      {
        p.transfers.push_back(move(k.restricted, avail, v.balance(k.restricted) - fromRestricted));
        p.closeAfter.push_back(k.restricted);
      }
      p.closeAfter.push_back(k.locked);
    }
    return p;
  };
  return R::of(spec(JournalTemplate::CasinoBet,
                    meta,
                    {
                      .idempotencyKey = key,
                      .links          = links,
                      .reads          = {avail, clearing, k.locked, k.restricted, k.required, k.wagered, k.source, lost},
                      .planner        = planner,
                      .plannerInput   = input,
                    }));
}

R win(const Meta& meta, const WinArgs& a)
{
  const Unit unit        = a.realAmount.unit;
  const Amount real      = a.realAmount.amount;
  const Amount bonusPart = a.bonusAmount ? a.bonusAmount->amount : 0;
  if (!allIn(unit, {a.bonusAmount}))
  {
    return R::fail("a win's parts must be in one money type and currency");
  }
  if (real < 0 || bonusPart < 0)
  {
    return R::fail("win parts must be >= 0");
  }
  if (bonusPart > 0 && !a.bonusId)
  {
    return R::fail("a bonus part needs a bonus id");
  }
  const AccountKey avail    = available(a.player, unit);
  const AccountKey clearing = aggregator(a.aggregator, unit);
  const auto key            = roundKey(a.aggregatorTxId);
  const auto links          = roundLinks(a.roundId, a.aggregatorTxId, a.bonusId);
  // A lost round: accepted, nothing moves (NothingToPost).
  if (real + bonusPart == 0)
  {
    return R::of(spec(JournalTemplate::CasinoWin,
                      meta,
                      {
                        .idempotencyKey = key,
                        .links          = links,
                        .reads          = {avail},
                        .planner =
                          [](const BalanceView&)
                        {
                          return Plan{};
                        },
                        .plannerInput = "zero",
                      }));
  }
  const auto realPart = real > 0 ? std::vector<TransferSpec>{move(clearing, avail, real)} : std::vector<TransferSpec>{};
  if (bonusPart == 0)
  {
    return R::of(spec(JournalTemplate::CasinoWin,
                      meta,
                      {
                        .idempotencyKey = key,
                        .links          = links,
                        .transfers      = realPart,
                      }));
  }

  const AccountKey locked = playerKey(AccountType::PlayerBonusLocked, a.player, unit, *a.bonusId);
  const AccountKey lost   = forfeit(unit);
  const auto planner      = [a, bonusPart, locked, lost, avail, clearing](const BalanceView& v)
  {
    if (v.isOpen(locked))
    {
      return Plan{.transfers = {move(clearing, locked, bonusPart)}};
    }
    if (a.ifClosed == ClosedBonusRoute::Completed)
    {
      const Amount pay = a.completedHeadroom < 0 ? bonusPart : std::min(bonusPart, a.completedHeadroom);
      return Plan{.transfers = {move(clearing, avail, pay), move(clearing, lost, bonusPart - pay)}};
    }
    return Plan{.transfers = {move(clearing, lost, bonusPart)}};
  };
  return R::of(
    spec(JournalTemplate::CasinoWin,
         meta,
         {
           .idempotencyKey = key,
           .links          = links,
           .transfers      = realPart,
           .reads          = {locked, lost, avail, clearing},
           .planner        = planner,
           .plannerInput   = std::to_string(bonusPart) + ";" + std::to_string(ledger_api::toInt(a.ifClosed)) + ";" + std::to_string(a.completedHeadroom),
         }));
}

JournalEntrySpec bonusEnd(const Meta& meta, const BonusRef& bonus, const std::string& why)
{
  const BonusKeys k      = bonusKeys(bonus.player, bonus.unit, bonus.bonusId);
  const AccountKey avail = available(bonus.player, bonus.unit);
  const AccountKey lost  = forfeit(bonus.unit);
  return spec(JournalTemplate::CasinoBonusEnd,
              meta,
              {
                .idempotencyKey = "bonus:" + bonus.bonusId + ":end",
                .links          = {link(LinkType::Bonus, bonus.bonusId)},
                .reads          = {k.locked, k.restricted, avail, lost},
                .planner =
                  [k, avail, lost](const BalanceView& v)
                {
                  if (!v.isOpen(k.locked))
                  {
                    return Plan::rejected("bonus already ended");
                  }
                  const Amount locked     = v.balance(k.locked);
                  const Amount restricted = v.balance(k.restricted);
                  return locked == 0 && restricted == 0 ? Plan::rejected("bonus holds no money; close its accounts instead")
                                                        : Plan{.transfers = {move(k.locked, lost, locked), move(k.restricted, avail, restricted)}};
                },
                .plannerInput = why,
                .closeAfter   = {k.locked, k.restricted},
              });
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
    {
      continue;
    }
    if (to->type == AccountType::CasinoAggregatorClearing && from->type != AccountType::CasinoAggregatorClearing)
    {
      legs.push_back(RolledBack{
        .account  = from->type,
        .toPlayer = -t.amount,
      });
    }
    else if (from->type == AccountType::CasinoAggregatorClearing && to->type != AccountType::CasinoAggregatorClearing)
    {
      legs.push_back(RolledBack{
        .account  = to->type,
        .toPlayer = t.amount,
      });
    }
  }
  return legs;
}

namespace
{

using BonusState = ledger_api::CasinoBonusState;

struct WalletKeys
{
  AccountKey restricted, winnings, allowance, allowanceSource, live, slot, slotSource;
};

WalletKeys walletKeys(OwnerId player, Unit unit, const std::string& bonusId)
{
  const Unit a = wallet::allowanceUnit(unit);
  const Unit s = wallet::slotUnit(unit.currency);
  return WalletKeys{
    .restricted      = playerKey(AccountType::PlayerRestricted, player, unit, bonusId),
    .winnings        = playerKey(AccountType::PlayerBonusWinnings, player, unit, bonusId),
    .allowance       = playerKey(AccountType::BonusAllowance, player, a, bonusId),
    .allowanceSource = houseKey(AccountType::BonusControlSource, a),
    .live            = playerKey(AccountType::BonusLive, player, s, bonusId),
    .slot            = playerKey(AccountType::BonusLiveSlot, player, s),
    .slotSource      = houseKey(AccountType::BonusControlSource, s),
  };
}

// The wallet's accounts, then `more`.
std::vector<AccountKey> walletReads(const WalletKeys& k, std::initializer_list<AccountKey> more = {})
{
  std::vector<AccountKey> reads{k.restricted, k.winnings, k.allowance, k.allowanceSource, k.live, k.slot, k.slotSource};
  reads.insert(reads.end(), more.begin(), more.end());
  return reads;
}

std::string notInBonusUnit()
{
  return "the amounts must be in the bonus's money type and currency";
}

BonusState stateOf(const BalanceView& v, const WalletKeys& k)
{
  if (!v.isOpen(k.live))
  {
    return v.isOpen(k.allowance) ? BonusState::Completed : BonusState::Cancelled;
  }
  return v.balance(k.live) == 1 ? BonusState::Active : BonusState::NotActive;
}

} // namespace

JournalEntrySpec rollback(const Meta& meta, const RollbackArgs& a)
{
  const auto links = [&]
  {
    std::vector<Link> l = roundLinks(a.roundId, a.aggregatorTxId, a.bonusId);
    for (const auto& target : a.targetTxIds)
    {
      if (target != a.aggregatorTxId)
      {
        l.push_back(link(LinkType::AggregatorTx, target));
      }
    }
    return l;
  }();
  const AccountKey avail              = available(a.player, a.unit);
  const AccountKey receivable         = playerKey(AccountType::PlayerReceivable, a.player, a.unit);
  const AccountKey clearing           = aggregator(a.aggregator, a.unit);
  const AccountKey lost               = forfeit(a.unit);
  const std::optional<WalletKeys> k   = a.bonusId ? std::optional<WalletKeys>(walletKeys(a.player, a.unit, *a.bonusId)) : std::nullopt;
  const std::vector<AccountKey> reads = k ? walletReads(*k, {avail, receivable, clearing, lost}) : std::vector<AccountKey>{avail, receivable, clearing, lost};

  std::map<AccountType, Amount> stakes, wins; // positive amounts per player-side account type
  std::string input;
  for (const auto& leg : a.legs)
  {
    (leg.toPlayer < 0 ? stakes : wins)[leg.account] += leg.toPlayer < 0 ? -leg.toPlayer : leg.toPlayer;
    input += std::to_string(ledger_api::toInt(leg.account)) + ":" + std::to_string(leg.toPlayer) + ";";
  }

  const auto planner = [stakes, wins, k, avail, receivable, clearing, lost](const BalanceView& v)
  {
    const auto amount = [](const std::map<AccountType, Amount>& m, AccountType t)
    {
      const auto it = m.find(t);
      return it == m.end() ? Amount{0} : it->second;
    };
    for (const auto* const m : {&stakes, &wins})
    {
      for (const auto& [type, x] : *m)
      {
        const bool known = type == AccountType::PlayerAvailable || type == AccountType::HouseBonusForfeit ||
                           ((type == AccountType::PlayerRestricted || type == AccountType::PlayerBonusWinnings) && m == &stakes) ||
                           (type == AccountType::PlayerBonusWinnings && m == &wins);
        if (!known)
        {
          return Plan::rejected("a target moved money this rollback can't return (account type " + ledger_api::toStringStd(type) + "): reverse it instead");
        }
      }
    }
    const bool walletLegs =
      amount(stakes, AccountType::PlayerRestricted) + amount(stakes, AccountType::PlayerBonusWinnings) + amount(wins, AccountType::PlayerBonusWinnings) > 0;
    if (walletLegs && !k)
    {
      return Plan::rejected("the targets belong to a casino bonus: name it");
    }
    const BonusState state = k ? stateOf(v, *k) : BonusState::NotActive;
    if (walletLegs && state == BonusState::NotActive)
    {
      return Plan::rejected("the bonus is not active");
    }

    Plan p;
    Amount toAvailable = amount(stakes, AccountType::PlayerAvailable) - amount(wins, AccountType::PlayerAvailable);
    if (const Amount x = amount(stakes, AccountType::PlayerRestricted); x > 0)
    {
      if (state == BonusState::Active)
      {
        p.transfers.push_back(move(clearing, k->restricted, x));
      }
      else
      {
        toAvailable += x; // the bonus settled: principal comes back free
      }
    }
    if (const Amount x = amount(stakes, AccountType::PlayerBonusWinnings); x > 0)
    {
      if (state == BonusState::Active)
      {
        p.transfers.push_back(move(clearing, k->winnings, x));
      }
      else
      {
        const Amount paid = state == BonusState::Completed ? std::min(x, v.balance(k->allowance)) : 0;
        toAvailable += paid;
        p.transfers.push_back(move(k->allowance, k->allowanceSource, paid));
        p.transfers.push_back(move(clearing, lost, x - paid));
      }
    }
    if (const Amount x = amount(wins, AccountType::PlayerBonusWinnings); x > 0)
    {
      if (state == BonusState::Completed)
      {
        return Plan::rejected("the win was settled with a completed bonus: needs review");
      }
      p.transfers.push_back(move(state == BonusState::Active ? k->winnings : lost, clearing, x));
    }
    p.transfers.push_back(move(lost, clearing, amount(wins, AccountType::HouseBonusForfeit)));

    if (toAvailable > 0)
    {
      p.transfers.push_back(move(clearing, avail, toAvailable));
    }
    else if (toAvailable < 0)
    {
      const Amount owed  = -toAvailable;
      const Amount taken = std::min(owed, std::max<Amount>(0, v.balance(avail)));
      p.transfers.push_back(move(avail, clearing, taken));
      p.transfers.push_back(move(receivable, clearing, owed - taken));
    }
    return p;
  };
  return spec(JournalTemplate::CasinoRollback,
              meta,
              {
                .idempotencyKey = roundKey(a.aggregatorTxId),
                .links          = links,
                .reads          = reads,
                .planner        = planner,
                .plannerInput   = input,
                .actsOn         = a.targetEntries,
              });
}

// --- Bonus wallet v2 ---------------------------------------------------------------------------

namespace wallet
{

Unit allowanceUnit(Unit money)
{
  return Unit{
    .moneyType = MoneyType::Allowance,
    .currency  = money.currency,
  };
}

Unit slotUnit(Currency currency)
{
  return Unit{
    .moneyType = MoneyType::BonusSlot,
    .currency  = currency,
  };
}

JournalEntrySpec reserveDeposit(const Meta& meta, OwnerId player, const std::string& depositUuid, const Funds& funds)
{
  return spec(JournalTemplate::CasinoDepositReserve,
              meta,
              {
                .idempotencyKey = "casino-deposit:" + depositUuid + ":reserve",
                .links          = {link(LinkType::PaymentTransaction, depositUuid)},
                .transfers = {move(available(player, funds.unit), playerKey(AccountType::PlayerRestricted, player, funds.unit, depositUuid), funds.amount)},
              });
}

JournalEntrySpec releaseDeposit(const Meta& meta, OwnerId player, Unit unit, const std::string& depositUuid)
{
  const AccountKey reserved = playerKey(AccountType::PlayerRestricted, player, unit, depositUuid);
  const AccountKey avail    = available(player, unit);
  return spec(JournalTemplate::CasinoDepositRelease,
              meta,
              {
                .idempotencyKey = "casino-deposit:" + depositUuid + ":release",
                .links          = {link(LinkType::PaymentTransaction, depositUuid)},
                .reads          = {reserved, avail},
                .planner =
                  [reserved, avail](const BalanceView& v)
                {
                  return v.isOpen(reserved) ? Plan{.transfers = {move(reserved, avail, v.balance(reserved))}}
                                            : Plan::rejected("the deposit's reservation is already used by a bonus or released");
                },
                .plannerInput = "release",
                .closeAfter   = {reserved},
              });
}

R activate(const Meta& meta, const ActivateArgs& a)
{
  if (!allIn(a.owner.unit, {a.cashoutCap}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  const std::optional<AccountKey> deposit =
    a.depositUuid ? std::optional<AccountKey>(playerKey(AccountType::PlayerRestricted, a.owner.player, a.owner.unit, *a.depositUuid)) : std::nullopt;
  const auto transfers =
    a.cashoutCap
      ? std::vector<TransferSpec>{move(k.slotSource, k.slot, 1), move(k.slotSource, k.live, 1), move(k.allowanceSource, k.allowance, a.cashoutCap->amount)}
      : std::vector<TransferSpec>{move(k.slotSource, k.slot, 1), move(k.slotSource, k.live, 1)};
  const auto planner = [k, deposit](const BalanceView& v)
  {
    if (!v.isOpen(k.live))
    {
      return Plan::rejected("the bonus already settled");
    }
    if (v.balance(k.slot) > 0)
    {
      return Plan::rejected("another casino bonus of the player is live");
    }
    if (!deposit)
    {
      return Plan{};
    }
    return v.isOpen(*deposit) ? Plan{.transfers = {move(*deposit, k.restricted, v.balance(*deposit))}}
                              : Plan::rejected("the deposit's reservation was released or used by another bonus");
  };
  return R::of(spec(JournalTemplate::CasinoWalletActivate,
                    meta,
                    {
                      .idempotencyKey = "wallet:" + a.owner.bonusId + ":activate",
                      .links          = deposit ? std::vector<Link>{link(LinkType::Bonus, a.owner.bonusId), link(LinkType::PaymentTransaction, *a.depositUuid)}
                                                : std::vector<Link>{link(LinkType::Bonus, a.owner.bonusId)},
                      .transfers      = transfers,
                      .reads          = deposit ? walletReads(k, {*deposit}) : walletReads(k),
                      .planner        = planner,
                      .plannerInput   = a.depositUuid.value_or(""),
                      .closeAfter     = deposit ? std::vector<AccountKey>{*deposit} : std::vector<AccountKey>{},
                    }));
}

R stake(const Meta& meta, const StakeArgs& a)
{
  if (!allIn(a.owner.unit, {a.stake}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k        = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  const AccountKey avail    = available(a.owner.player, a.owner.unit);
  const AccountKey clearing = aggregator(a.aggregator, a.owner.unit);
  const auto planner        = [a, k, avail, clearing](const BalanceView& v)
  {
    if (stateOf(v, k) != BonusState::Active)
    {
      return Plan::rejected("the bonus is not active");
    }
    const Amount principal = v.balance(k.restricted);
    const Amount free      = std::max<Amount>(0, v.balance(avail));
    const Amount held      = v.balance(k.winnings);
    // Three balances can add up past int64; the stake can't, so the minimum fits.
    const __int128 spendable = static_cast<__int128>(principal) + free + held;
    const Amount wanted      = a.partial ? static_cast<Amount>(std::min<__int128>(a.stake.amount, spendable)) : a.stake.amount;
    if (wanted == 0)
    {
      return Plan::rejected("no money for the stake");
    }
    const Amount fromPrinc = std::min(wanted, principal);
    const Amount fromFree  = std::min(wanted - fromPrinc, free);
    const Amount fromHeld  = std::min(wanted - fromPrinc - fromFree, held);
    const Amount rest      = wanted - fromPrinc - fromFree - fromHeld;
    return Plan{.transfers = {move(k.restricted, clearing, fromPrinc),
                              move(avail, clearing, fromFree + rest), // short: the engine refuses
                              move(k.winnings, clearing, fromHeld)}};
  };
  return R::of(spec(JournalTemplate::CasinoBet,
                    meta,
                    {
                      .idempotencyKey = roundKey(a.aggregatorTxId),
                      .links          = roundLinks(a.roundId, a.aggregatorTxId, a.owner.bonusId),
                      .reads          = walletReads(k, {avail, clearing}),
                      .planner        = planner,
                      .plannerInput   = std::to_string(a.stake.amount) + (a.partial ? ";partial" : ""),
                    }));
}

R win(const Meta& meta, const WinArgs& a)
{
  if (!allIn(a.owner.unit, {a.funds}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k        = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  const AccountKey avail    = available(a.owner.player, a.owner.unit);
  const AccountKey clearing = aggregator(a.aggregator, a.owner.unit);
  const AccountKey lost     = forfeit(a.owner.unit);
  const auto planner        = [amount = a.funds.amount, k, avail, clearing, lost](const BalanceView& v)
  {
    switch (stateOf(v, k))
    {
      case BonusState::Active:
        return Plan{.transfers = {move(clearing, k.winnings, amount)}};
      case BonusState::Completed:
      {
        const Amount paid = std::min(amount, v.balance(k.allowance));
        return Plan{.transfers = {move(clearing, avail, paid), move(k.allowance, k.allowanceSource, paid), move(clearing, lost, amount - paid)}};
      }
      case BonusState::Cancelled:
        return Plan{.transfers = {move(clearing, lost, amount)}};
      default:
        return Plan::rejected("the bonus is not active");
    }
  };
  return R::of(spec(JournalTemplate::CasinoWin,
                    meta,
                    {
                      .idempotencyKey = roundKey(a.aggregatorTxId),
                      .links          = roundLinks(a.roundId, a.aggregatorTxId, a.owner.bonusId),
                      .reads          = walletReads(k, {avail, clearing, lost}),
                      .planner        = planner,
                      .plannerInput   = std::to_string(a.funds.amount),
                    }));
}

R hold(const Meta& meta, const Owner& owner, const Funds& funds, std::string idempotencyKey)
{
  if (funds.unit != owner.unit)
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k = walletKeys(owner.player, owner.unit, owner.bonusId);
  return R::of(spec(JournalTemplate::CasinoWalletHold,
                    meta,
                    {
                      .idempotencyKey = std::move(idempotencyKey),
                      .links          = {link(LinkType::Bonus, owner.bonusId)},
                      .transfers      = {move(available(owner.player, owner.unit), k.winnings, funds.amount)},
                      .reads          = walletReads(k),
                      .planner =
                        [k](const BalanceView& v)
                      {
                        return stateOf(v, k) == BonusState::Active ? Plan{} : Plan::rejected("the bonus is not active");
                      },
                      .plannerInput = "hold",
                    }));
}

R settle(const Meta& meta, const SettleArgs& a)
{
  if (!allIn(a.owner.unit, {a.bonusBalance, a.cashoutCap}))
  {
    return R::fail(notInBonusUnit());
  }
  const Amount bonusBalance = a.bonusBalance.amount;
  const WalletKeys k        = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  const AccountKey avail    = available(a.owner.player, a.owner.unit);
  const AccountKey lost     = forfeit(a.owner.unit);
  const AccountKey expense  = houseKey(AccountType::HouseBonusExpense, a.owner.unit, a.campaign);
  const auto planner        = [a, bonusBalance, k, avail, lost, expense](const BalanceView& v)
  {
    const BonusState state = stateOf(v, k);
    if (state == BonusState::NotActive)
    {
      return Plan::rejected("the bonus is not active");
    }
    if (state == BonusState::Cancelled || (state == BonusState::Completed && !a.completed))
    {
      return Plan{}; // a late settle of a cancelled bonus pays nothing
    }
    if (state == BonusState::Completed)
    {
      const Amount paid = std::min(bonusBalance, v.balance(k.allowance));
      return Plan{.transfers = {move(expense, avail, paid), move(k.allowance, k.allowanceSource, paid)}};
    }

    // Live: this settle ends it.
    const Amount held      = v.balance(k.winnings);
    const Amount principal = v.balance(k.restricted);
    const std::vector<TransferSpec> unlock{move(k.restricted, avail, principal), move(k.live, k.slotSource, 1), move(k.slot, k.slotSource, 1)};
    if (!a.completed)
    {
      Plan p{
        .transfers  = unlock,
        .closeAfter = {k.winnings, k.restricted, k.live, k.allowance},
      };
      p.transfers.push_back(move(k.winnings, lost, held));
      p.transfers.push_back(move(k.allowance, k.allowanceSource, v.balance(k.allowance)));
      return p;
    }
    const Amount frozenCap    = a.cashoutCap && a.cashoutCap->amount > 0 ? a.cashoutCap->amount : 0;
    const Amount allowance    = v.balance(k.allowance) + frozenCap;
    const Amount released     = std::min(held + bonusBalance, allowance);
    const Amount realReleased = std::min(held, released);
    const Amount bonusCredit  = released - realReleased;
    Plan p{
      .transfers  = unlock,
      .closeAfter = {k.winnings, k.restricted, k.live},
    };
    if (frozenCap > 0)
    {
      p.transfers.push_back(move(k.allowanceSource, k.allowance, frozenCap));
    }
    p.transfers.push_back(move(k.winnings, avail, realReleased));
    p.transfers.push_back(move(k.winnings, lost, held - realReleased));
    p.transfers.push_back(move(expense, avail, bonusCredit));
    p.transfers.push_back(move(k.allowance, k.allowanceSource, released));
    return p;
  };
  return R::of(spec(JournalTemplate::CasinoWalletSettle,
                    meta,
                    {
                      .idempotencyKey = "wallet:" + a.owner.bonusId + ":settle:" + a.externalId,
                      .links          = {link(LinkType::Bonus, a.owner.bonusId), link(LinkType::Campaign, a.campaign)},
                      .reads          = walletReads(k, {avail, lost, expense}),
                      .planner        = planner,
                      .plannerInput   = std::to_string(bonusBalance) + ";" + (a.completed ? "completed" : "cancelled") + ";" +
                                      (a.cashoutCap ? std::to_string(a.cashoutCap->amount) : ""),
                    }));
}

} // namespace wallet

} // namespace ledger::templates::casino
