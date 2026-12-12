#include "ledger/templates/casino.h"

#include "generated/cpp/enums/CasinoBonusState.hpp"
#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <map>

namespace ledger::templates::casino
{

using namespace chart;

namespace
{

using R = Result<JournalEntrySpec>;

AccountKey available(OwnerId p, Unit u) noexcept
{
  return playerKey(AccountType::PlayerAvailable, p, u);
}

AccountKey aggregator(const std::string& a, Unit u) noexcept
{
  return houseKey(AccountType::CasinoAggregatorClearing, u, a);
}

AccountKey forfeit(Unit u) noexcept
{
  return houseKey(AccountType::HouseBonusForfeit, u);
}

TransferSpec move(const AccountKey& from, const AccountKey& to, Amount amount) noexcept
{
  return TransferSpec{
    .from     = from,
    .to       = to,
    .amount   = amount,
    .groupRef = std::nullopt,
  };
}

Link link(LinkType type, const std::string& ref) noexcept
{
  return Link{
    .type = type,
    .ref  = ref,
  };
}

// A round's callback: its key and links.
std::string roundKey(const std::string& txId) noexcept
{
  return "casino:" + txId;
}

std::vector<Link> roundLinks(const std::string& roundId, const std::string& txId, const std::optional<std::string>& bonusId) noexcept
{
  return bonusId ? std::vector<Link>{link(LinkType::GameRound, roundId), link(LinkType::AggregatorTx, txId), link(LinkType::Bonus, *bonusId)}
                 : std::vector<Link>{link(LinkType::GameRound, roundId), link(LinkType::AggregatorTx, txId)};
}

} // namespace

// The bonus wallet's units.
Unit allowanceUnit(Unit money) noexcept
{
  return Unit{
    .moneyType = MoneyType::Allowance,
    .currency  = money.currency,
  };
}

Unit slotUnit(Currency currency) noexcept
{
  return Unit{
    .moneyType = MoneyType::BonusSlot,
    .currency  = currency,
  };
}

namespace
{

using BonusState = ledger_api::CasinoBonusState;

struct WalletKeys
{
  AccountKey restricted, winnings, allowance, allowanceSource, live, slot, slotSource;
};

WalletKeys walletKeys(OwnerId player, Unit unit, const std::string& bonusId) noexcept
{
  const Unit a = allowanceUnit(unit);
  const Unit s = slotUnit(unit.currency);
  return WalletKeys{
    .restricted      = playerKey(AccountType::PlayerBonusDeposit, player, unit, bonusId),
    .winnings        = playerKey(AccountType::PlayerBonusWinnings, player, unit, bonusId),
    .allowance       = playerKey(AccountType::BonusAllowance, player, a, bonusId),
    .allowanceSource = houseKey(AccountType::BonusControlSource, a),
    .live            = playerKey(AccountType::BonusLive, player, s, bonusId),
    .slot            = playerKey(AccountType::BonusLiveSlot, player, s),
    .slotSource      = houseKey(AccountType::BonusControlSource, s),
  };
}

// The wallet's accounts, then `more`.
std::vector<AccountKey> walletReads(const WalletKeys& k, std::initializer_list<AccountKey> more = {}) noexcept
{
  std::vector<AccountKey> reads{k.restricted, k.winnings, k.allowance, k.allowanceSource, k.live, k.slot, k.slotSource};
  reads.insert(reads.end(), more.begin(), more.end());
  return reads;
}

std::string notInBonusUnit() noexcept
{
  return "the amounts must be in the bonus's money type and currency";
}

BonusState stateOf(const BalanceView& v, const WalletKeys& k) noexcept
{
  if (!v.isOpen(k.live))
  {
    return v.isOpen(k.allowance) ? BonusState::Completed : BonusState::Cancelled;
  }
  return v.balance(k.live) == 1 ? BonusState::Active : BonusState::NotActive;
}

} // namespace

namespace
{

R bonusBet(const Meta& meta, const BetArgs& a, const Owner& owner) noexcept
{
  if (!allIn(owner.unit, {a.stake}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k        = walletKeys(owner.player, owner.unit, owner.bonusId);
  const AccountKey avail    = available(owner.player, owner.unit);
  const AccountKey clearing = aggregator(a.aggregator, owner.unit);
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
  return R::of(spec(JournalTemplate::CasinoBetPlaced,
                    meta,
                    {
                      .idempotencyKey = roundKey(a.aggregatorTxId),
                      .links          = roundLinks(a.roundId, a.aggregatorTxId, owner.bonusId),
                      .reads          = walletReads(k, {avail, clearing}),
                      .planner        = planner,
                      .plannerInput   = std::to_string(a.stake.amount) + (a.partial ? ";partial" : ""),
                    }));
}

R bonusWin(const Meta& meta, const WinArgs& a, const Owner& owner) noexcept
{
  if (!allIn(owner.unit, {a.funds}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k        = walletKeys(owner.player, owner.unit, owner.bonusId);
  const AccountKey avail    = available(owner.player, owner.unit);
  const AccountKey clearing = aggregator(a.aggregator, owner.unit);
  const AccountKey lost     = forfeit(owner.unit);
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
  return R::of(spec(JournalTemplate::CasinoWinPaid,
                    meta,
                    {
                      .idempotencyKey = roundKey(a.aggregatorTxId),
                      .links          = roundLinks(a.roundId, a.aggregatorTxId, owner.bonusId),
                      .reads          = walletReads(k, {avail, clearing, lost}),
                      .planner        = planner,
                      .plannerInput   = std::to_string(a.funds.amount),
                    }));
}

} // namespace

R betPlaced(const Meta& meta, const BetArgs& a) noexcept
{
  const Unit unit          = a.stake.unit;
  const Amount stakeAmount = a.stake.amount;
  if (stakeAmount <= 0)
  {
    return R::fail("stake must be > 0");
  }
  if (a.bonusId)
  {
    return bonusBet(meta,
                    a,
                    Owner{
                      .player  = a.player,
                      .unit    = unit,
                      .bonusId = *a.bonusId,
                    });
  }
  const AccountKey avail    = available(a.player, unit);
  const AccountKey clearing = aggregator(a.aggregator, unit);
  const std::string input   = std::to_string(a.player) + ";" + a.aggregator + ";" + std::to_string(stakeAmount);
  const auto key            = roundKey(a.aggregatorTxId);
  const auto links          = roundLinks(a.roundId, a.aggregatorTxId, std::nullopt);
  if (!a.partial)
  {
    return R::of(spec(JournalTemplate::CasinoBetPlaced,
                      meta,
                      {
                        .idempotencyKey = key,
                        .links          = links,
                        .transfers      = {move(avail, clearing, stakeAmount)},
                        .plannerInput   = input,
                      }));
  }
  return R::of(spec(JournalTemplate::CasinoBetPlaced,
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

R winPaid(const Meta& meta, const WinArgs& a) noexcept
{
  if (a.funds.amount < 0)
  {
    return R::fail("a win must be >= 0");
  }
  if (a.bonusId)
  {
    return bonusWin(meta,
                    a,
                    Owner{
                      .player  = a.player,
                      .unit    = a.funds.unit,
                      .bonusId = *a.bonusId,
                    });
  }
  const AccountKey avail    = available(a.player, a.funds.unit);
  const AccountKey clearing = aggregator(a.aggregator, a.funds.unit);
  const auto key            = roundKey(a.aggregatorTxId);
  const auto links          = roundLinks(a.roundId, a.aggregatorTxId, std::nullopt);
  if (a.funds.amount == 0)
  {
    // A lost round: accepted, nothing moves (NothingToPost).
    return R::of(spec(JournalTemplate::CasinoWinPaid,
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
  return R::of(spec(JournalTemplate::CasinoWinPaid,
                    meta,
                    {
                      .idempotencyKey = key,
                      .links          = links,
                      .transfers      = {move(clearing, avail, a.funds.amount)},
                    }));
}

// --- Rollback ----------------------------------------------------------------------------------
std::vector<RolledBack> legsOf(const StoredEntry& entry, const std::function<std::optional<AccountKey>(AccountId)>& keyOf) noexcept
{
  std::vector<RolledBack> legs;
  if (!keyOf)
  {
    return legs; // nothing names the accounts
  }
  for (const auto& t : entry.transfers())
  {
    const auto from = keyOf(t.from_account_id().value());
    const auto to   = keyOf(t.to_account_id().value());
    if (!from || !to)
    {
      continue;
    }
    if (to->type == AccountType::CasinoAggregatorClearing && from->type != AccountType::CasinoAggregatorClearing)
    {
      legs.push_back(RolledBack{
        .account  = from->type,
        .toPlayer = -t.amount().value(),
      });
    }
    else if (from->type == AccountType::CasinoAggregatorClearing && to->type != AccountType::CasinoAggregatorClearing)
    {
      legs.push_back(RolledBack{
        .account  = to->type,
        .toPlayer = t.amount().value(),
      });
    }
  }
  return legs;
}

JournalEntrySpec rolledBack(const Meta& meta, const RollbackArgs& a) noexcept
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
  const AccountKey debt               = playerKey(AccountType::PlayerDebt, a.player, a.unit);
  const AccountKey clearing           = aggregator(a.aggregator, a.unit);
  const AccountKey lost               = forfeit(a.unit);
  const std::optional<WalletKeys> k   = a.bonusId ? std::optional<WalletKeys>(walletKeys(a.player, a.unit, *a.bonusId)) : std::nullopt;
  const std::vector<AccountKey> reads = k ? walletReads(*k, {avail, debt, clearing, lost}) : std::vector<AccountKey>{avail, debt, clearing, lost};

  std::map<AccountType, Amount> stakes, wins; // positive amounts per player-side account type
  std::string input;
  bool overflow = false; // legs whose amounts don't fit an Amount: the rollback is refused
  for (const auto& leg : a.legs)
  {
    const auto size = leg.toPlayer < 0 ? checked::neg(leg.toPlayer) : std::optional<Amount>(leg.toPlayer);
    Amount& sum     = (leg.toPlayer < 0 ? stakes : wins).try_emplace(leg.account, 0).first->second;
    const auto next = size ? checked::add(sum, *size) : std::nullopt;
    overflow        = overflow || !next;
    sum             = next.value_or(sum);
    input += std::to_string(ledger_api::toInt(leg.account)) + ":" + std::to_string(leg.toPlayer) + ";";
  }

  const auto planner = [stakes, wins, k, avail, debt, clearing, lost, overflow](const BalanceView& v)
  {
    if (overflow)
    {
      return Plan::rejected("the targets' amounts overflow");
    }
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
                           ((type == AccountType::PlayerBonusDeposit || type == AccountType::PlayerBonusWinnings) && m == &stakes) ||
                           (type == AccountType::PlayerBonusWinnings && m == &wins);
        if (!known)
        {
          return Plan::rejected("a target moved money this rollback can't return (account type " + ledger_api::toStringStd(type) + "): reverse it instead");
        }
      }
    }
    const bool walletLegs =
      amount(stakes, AccountType::PlayerBonusDeposit) + amount(stakes, AccountType::PlayerBonusWinnings) + amount(wins, AccountType::PlayerBonusWinnings) > 0;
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
    if (const Amount x = amount(stakes, AccountType::PlayerBonusDeposit); x > 0)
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
      p.transfers.push_back(move(debt, clearing, owed - taken));
    }
    return p;
  };
  return spec(JournalTemplate::CasinoRolledBack,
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

// --- The bonus wallet --------------------------------------------------------------------------

JournalEntrySpec depositReserved(const Meta& meta, OwnerId player, const std::string& depositUuid, const Funds& funds) noexcept
{
  return spec(JournalTemplate::CasinoDepositReserved,
              meta,
              {
                .idempotencyKey = "casino-deposit:" + depositUuid + ":reserve",
                .links          = {link(LinkType::PaymentTransaction, depositUuid)},
                .transfers = {move(available(player, funds.unit), playerKey(AccountType::PlayerBonusDeposit, player, funds.unit, depositUuid), funds.amount)},
              });
}

JournalEntrySpec depositReleased(const Meta& meta, OwnerId player, Unit unit, const std::string& depositUuid) noexcept
{
  const AccountKey reserved = playerKey(AccountType::PlayerBonusDeposit, player, unit, depositUuid);
  const AccountKey avail    = available(player, unit);
  return spec(JournalTemplate::CasinoDepositReleased,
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

R bonusActivated(const Meta& meta, const ActivateArgs& a) noexcept
{
  if (!allIn(a.owner.unit, {a.cashoutCap}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k = walletKeys(a.owner.player, a.owner.unit, a.owner.bonusId);
  const std::optional<AccountKey> deposit =
    a.depositUuid ? std::optional<AccountKey>(playerKey(AccountType::PlayerBonusDeposit, a.owner.player, a.owner.unit, *a.depositUuid)) : std::nullopt;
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
  return R::of(spec(JournalTemplate::CasinoBonusActivated,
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

R bonusWinHeld(const Meta& meta, const Owner& owner, const Funds& funds, std::string idempotencyKey) noexcept
{
  if (funds.unit != owner.unit)
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k = walletKeys(owner.player, owner.unit, owner.bonusId);
  return R::of(spec(JournalTemplate::CasinoBonusWinHeld,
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

R bonusSettled(const Meta& meta, const SettleArgs& a) noexcept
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
  return R::of(spec(JournalTemplate::CasinoBonusSettled,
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

} // namespace ledger::templates::casino
