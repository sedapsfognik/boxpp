#include "ledger/templates/casino.h"

#include "generated/cpp/enums/CasinoBonusState.hpp"
#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"
#include "ledger/templates/requests.h"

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

// A round's callback as its request (CasinoBetPlaced, CasinoWinPaid, CasinoRolledBack: a
// CasinoRound) carries it, read once.
struct Round
{
  OwnerId player = 0;
  std::string aggregator; // counterparty ref of casino_aggregator_clearing
  std::string roundId;
  std::string aggregatorTxId;                        // the callback id: idempotency key
  std::optional<std::string> bonusId = std::nullopt; // the live bonus that owns the round, if any
};

template<class Request>
Round roundOf(const Request& request) noexcept
{
  return Round{
    .player         = request.player_id().value(),
    .aggregator     = request.aggregator_id().value(),
    .roundId        = request.round_id().value(),
    .aggregatorTxId = request.aggregator_tx_id().value(),
    .bonusId        = textOf(request.bonus_id()),
  };
}

// A bonus's wallet: its player, the unit of its money (every Funds passed with it must be in it) and
// the bonus.
struct Owner
{
  OwnerId player = 0;
  Unit unit;
  std::string bonusId;
};

// A required nested model's refusal.
std::string missing(const char* field) noexcept
{
  return std::string(field) + " is missing";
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
  if (v.status(k.live) != AccountStatus::Open)
  {
    return v.status(k.allowance) == AccountStatus::Open ? BonusState::Completed : BonusState::Cancelled;
  }
  return v.balance(k.live) == 1 ? BonusState::Active : BonusState::NotActive;
}

} // namespace

namespace
{

R bonusBet(const Meta& meta, const Round& round, const Funds& stake, bool partial, const Owner& owner) noexcept
{
  if (!allIn(owner.unit, {stake}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k        = walletKeys(owner.player, owner.unit, owner.bonusId);
  const AccountKey avail    = available(owner.player, owner.unit);
  const AccountKey clearing = aggregator(round.aggregator, owner.unit);
  const auto planner        = [stakeAmount = stake.amount, partial, k, avail, clearing](const BalanceView& v) noexcept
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
    const Amount wanted      = partial ? static_cast<Amount>(std::min<__int128>(stakeAmount, spendable)) : stakeAmount;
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
                      .idempotencyKey = roundKey(round.aggregatorTxId),
                      .links          = roundLinks(round.roundId, round.aggregatorTxId, owner.bonusId),
                      .reads          = walletReads(k, {avail, clearing}),
                      .planner        = planner,
                      .plannerInput   = std::to_string(stake.amount) + (partial ? ";partial" : ""),
                    }));
}

R bonusWin(const Meta& meta, const Round& round, const Funds& funds, const Owner& owner) noexcept
{
  if (!allIn(owner.unit, {funds}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k        = walletKeys(owner.player, owner.unit, owner.bonusId);
  const AccountKey avail    = available(owner.player, owner.unit);
  const AccountKey clearing = aggregator(round.aggregator, owner.unit);
  const AccountKey lost     = forfeit(owner.unit);
  const auto planner        = [amount = funds.amount, k, avail, clearing, lost](const BalanceView& v) noexcept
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
                      .idempotencyKey = roundKey(round.aggregatorTxId),
                      .links          = roundLinks(round.roundId, round.aggregatorTxId, owner.bonusId),
                      .reads          = walletReads(k, {avail, clearing, lost}),
                      .planner        = planner,
                      .plannerInput   = std::to_string(funds.amount),
                    }));
}

} // namespace

R betPlaced(const Meta& meta, const CasinoBetPlaced& request) noexcept
{
  const std::optional<Funds> stake = fundsOf(request.stake());
  if (!stake)
  {
    return R::fail(missing("stake"));
  }
  const Round round        = roundOf(request);
  const bool partial       = request.partial().value_or(false);
  const Unit unit          = stake->unit;
  const Amount stakeAmount = stake->amount;
  if (stakeAmount <= 0)
  {
    return R::fail("stake must be > 0");
  }
  if (round.bonusId)
  {
    return bonusBet(meta,
                    round,
                    *stake,
                    partial,
                    Owner{
                      .player  = round.player,
                      .unit    = unit,
                      .bonusId = *round.bonusId,
                    });
  }
  const AccountKey avail    = available(round.player, unit);
  const AccountKey clearing = aggregator(round.aggregator, unit);
  const std::string input   = std::to_string(round.player) + ";" + round.aggregator + ";" + std::to_string(stakeAmount);
  const auto key            = roundKey(round.aggregatorTxId);
  const auto links          = roundLinks(round.roundId, round.aggregatorTxId, std::nullopt);
  if (!partial)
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
                        [avail, clearing, stake = stakeAmount](const BalanceView& v) noexcept
                      {
                        const Amount taken = std::min(stake, std::max<Amount>(0, v.balance(avail)));
                        return taken == 0 ? Plan::rejected("no money for the stake") : Plan{.transfers = {move(avail, clearing, taken)}};
                      },
                      .plannerInput = input + ";partial",
                    }));
}

R winPaid(const Meta& meta, const CasinoWinPaid& request) noexcept
{
  const std::optional<Funds> funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail(missing("funds"));
  }
  const Round round = roundOf(request);
  if (funds->amount < 0)
  {
    return R::fail("a win must be >= 0");
  }
  if (round.bonusId)
  {
    return bonusWin(meta,
                    round,
                    *funds,
                    Owner{
                      .player  = round.player,
                      .unit    = funds->unit,
                      .bonusId = *round.bonusId,
                    });
  }
  const AccountKey avail    = available(round.player, funds->unit);
  const AccountKey clearing = aggregator(round.aggregator, funds->unit);
  const auto key            = roundKey(round.aggregatorTxId);
  const auto links          = roundLinks(round.roundId, round.aggregatorTxId, std::nullopt);
  if (funds->amount == 0)
  {
    // A lost round: accepted, nothing moves (NothingToPost).
    return R::of(spec(JournalTemplate::CasinoWinPaid,
                      meta,
                      {
                        .idempotencyKey = key,
                        .links          = links,
                        .reads          = {avail},
                        .planner =
                          [](const BalanceView&) noexcept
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
                      .transfers      = {move(clearing, avail, funds->amount)},
                    }));
}

// --- Rollback ----------------------------------------------------------------------------------
std::vector<RolledBack> legsOf(const JournalEntryData& entry, const std::function<std::optional<AccountKey>(AccountId)>& keyOf) noexcept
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

R rolledBack(const Meta& meta, const CasinoRolledBack& request, const std::vector<RolledBack>& legs, const std::vector<JournalEntryId>& targetEntries) noexcept
{
  const std::optional<Unit> moneyUnit = unitOf(request.money_config());
  if (!moneyUnit)
  {
    return R::fail(missing("money_config"));
  }
  const Unit unit                            = *moneyUnit;
  const Round round                          = roundOf(request);
  const std::vector<std::string> targetTxIds = textsOf(request.target_tx_ids());
  const auto links                           = [&]() noexcept
  {
    std::vector<Link> l = roundLinks(round.roundId, round.aggregatorTxId, round.bonusId);
    for (const auto& target : targetTxIds)
    {
      if (target != round.aggregatorTxId)
      {
        l.push_back(link(LinkType::AggregatorTx, target));
      }
    }
    return l;
  }();
  const AccountKey avail              = available(round.player, unit);
  const AccountKey debt               = playerKey(AccountType::PlayerDebt, round.player, unit);
  const AccountKey clearing           = aggregator(round.aggregator, unit);
  const AccountKey lost               = forfeit(unit);
  const std::optional<WalletKeys> k   = round.bonusId ? std::optional<WalletKeys>(walletKeys(round.player, unit, *round.bonusId)) : std::nullopt;
  const std::vector<AccountKey> reads = k ? walletReads(*k, {avail, debt, clearing, lost}) : std::vector<AccountKey>{avail, debt, clearing, lost};

  std::map<AccountType, Amount> stakes, wins; // positive amounts per player-side account type
  std::string input;
  bool overflow = false; // legs whose amounts don't fit an Amount: the rollback is refused
  for (const auto& leg : legs)
  {
    const auto size = leg.toPlayer < 0 ? checked::neg(leg.toPlayer) : std::optional<Amount>(leg.toPlayer);
    Amount& sum     = (leg.toPlayer < 0 ? stakes : wins).try_emplace(leg.account, 0).first->second;
    const auto next = size ? checked::add(sum, *size) : std::nullopt;
    overflow        = overflow || !next;
    sum             = next.value_or(sum);
    input += std::to_string(ledger_api::toInt(leg.account)) + ":" + std::to_string(leg.toPlayer) + ";";
  }

  const auto planner = [stakes, wins, k, avail, debt, clearing, lost, overflow](const BalanceView& v) noexcept
  {
    if (overflow)
    {
      return Plan::rejected("the targets' amounts overflow");
    }
    const auto amount = [](const std::map<AccountType, Amount>& m, AccountType t) noexcept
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
  return R::of(spec(JournalTemplate::CasinoRolledBack,
                    meta,
                    {
                      .idempotencyKey = roundKey(round.aggregatorTxId),
                      .links          = links,
                      .reads          = reads,
                      .planner        = planner,
                      .plannerInput   = input,
                      .actsOn         = targetEntries,
                    }));
}

// --- The bonus wallet --------------------------------------------------------------------------

R depositReserved(const Meta& meta, const CasinoDepositReserved& request) noexcept
{
  const std::optional<Funds> funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail(missing("funds"));
  }
  const OwnerId player          = request.player_id().value();
  const std::string depositUuid = request.deposit_id().value();
  const AccountKey reserved     = playerKey(AccountType::PlayerBonusDeposit, player, funds->unit, depositUuid);
  return R::of(spec(JournalTemplate::CasinoDepositReserved,
                    meta,
                    {
                      .idempotencyKey = "casino-deposit:" + depositUuid + ":reserve",
                      .links          = {link(LinkType::PaymentTransaction, depositUuid)},
                      .transfers      = {move(available(player, funds->unit), reserved, funds->amount)},
                    }));
}

R depositReleased(const Meta& meta, const CasinoDepositReleased& request) noexcept
{
  const std::optional<Unit> unit = unitOf(request.money_config());
  if (!unit)
  {
    return R::fail(missing("money_config"));
  }
  const OwnerId player          = request.player_id().value();
  const std::string depositUuid = request.deposit_id().value();
  const AccountKey reserved     = playerKey(AccountType::PlayerBonusDeposit, player, *unit, depositUuid);
  const AccountKey avail        = available(player, *unit);
  return R::of(spec(JournalTemplate::CasinoDepositReleased,
                    meta,
                    {
                      .idempotencyKey = "casino-deposit:" + depositUuid + ":release",
                      .links          = {link(LinkType::PaymentTransaction, depositUuid)},
                      .reads          = {reserved, avail},
                      .planner =
                        [reserved, avail](const BalanceView& v) noexcept
                      {
                        return v.status(reserved) == AccountStatus::Open ? Plan{.transfers = {move(reserved, avail, v.balance(reserved))}}
                                                                         : Plan::rejected("the deposit's reservation is already used by a bonus or released");
                      },
                      .plannerInput = "release",
                      .closeAfter   = {reserved},
                    }));
}

R bonusActivated(const Meta& meta, const CasinoBonusActivated& request) noexcept
{
  const std::optional<Unit> unit = unitOf(request.money_config());
  if (!unit)
  {
    return R::fail(missing("money_config"));
  }
  const Owner owner{
    .player  = request.player_id().value(),
    .unit    = *unit,
    .bonusId = request.bonus_id().value(),
  };
  const std::optional<std::string> depositUuid = textOf(request.deposit_id());   // its reservation becomes the bonus's principal
  const std::optional<Funds> cashoutCap        = fundsOf(request.cashout_cap()); // fixed mode: the cap; freespin mode: none, frozen at settlement
  if (!allIn(owner.unit, {cashoutCap}))
  {
    return R::fail(notInBonusUnit());
  }
  const WalletKeys k = walletKeys(owner.player, owner.unit, owner.bonusId);
  const std::optional<AccountKey> deposit =
    depositUuid ? std::optional<AccountKey>(playerKey(AccountType::PlayerBonusDeposit, owner.player, owner.unit, *depositUuid)) : std::nullopt;
  const auto transfers =
    cashoutCap
      ? std::vector<TransferSpec>{move(k.slotSource, k.slot, 1), move(k.slotSource, k.live, 1), move(k.allowanceSource, k.allowance, cashoutCap->amount)}
      : std::vector<TransferSpec>{move(k.slotSource, k.slot, 1), move(k.slotSource, k.live, 1)};
  const auto planner = [k, deposit](const BalanceView& v) noexcept
  {
    if (v.status(k.live) != AccountStatus::Open)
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
    return v.status(*deposit) == AccountStatus::Open ? Plan{.transfers = {move(*deposit, k.restricted, v.balance(*deposit))}}
                                                     : Plan::rejected("the deposit's reservation was released or used by another bonus");
  };
  const auto links = deposit && depositUuid ? std::vector<Link>{link(LinkType::Bonus, owner.bonusId), link(LinkType::PaymentTransaction, *depositUuid)}
                                            : std::vector<Link>{link(LinkType::Bonus, owner.bonusId)};
  return R::of(spec(JournalTemplate::CasinoBonusActivated,
                    meta,
                    {
                      .idempotencyKey = "wallet:" + owner.bonusId + ":activate",
                      .links          = links,
                      .transfers      = transfers,
                      .reads          = deposit ? walletReads(k, {*deposit}) : walletReads(k),
                      .planner        = planner,
                      .plannerInput   = depositUuid.value_or(""),
                      .closeAfter     = deposit ? std::vector<AccountKey>{*deposit} : std::vector<AccountKey>{},
                    }));
}

R bonusWinHeld(const Meta& meta, const CasinoBonusWinHeld& request) noexcept
{
  const std::optional<Funds> funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail(missing("funds"));
  }
  // The bonus's unit is the win's: the request names no other.
  const Owner owner{
    .player  = request.player_id().value(),
    .unit    = funds->unit,
    .bonusId = request.bonus_id().value(),
  };
  const WalletKeys k = walletKeys(owner.player, owner.unit, owner.bonusId);
  return R::of(spec(JournalTemplate::CasinoBonusWinHeld,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .links          = {link(LinkType::Bonus, owner.bonusId)},
                      .transfers      = {move(available(owner.player, owner.unit), k.winnings, funds->amount)},
                      .reads          = walletReads(k),
                      .planner =
                        [k](const BalanceView& v) noexcept
                      {
                        return stateOf(v, k) == BonusState::Active ? Plan{} : Plan::rejected("the bonus is not active");
                      },
                      .plannerInput = "hold",
                    }));
}

R bonusSettled(const Meta& meta, const CasinoBonusSettled& request) noexcept
{
  const std::optional<Funds> balance = fundsOf(request.bonus_balance()); // the casino's bonus balance being settled
  if (!balance)
  {
    return R::fail(missing("bonus_balance"));
  }
  const Owner owner{
    .player  = request.player_id().value(),
    .unit    = balance->unit,
    .bonusId = request.bonus_id().value(),
  };
  const std::string campaign            = request.campaign_id().value();   // house_bonus_expense(campaign) pays the bonus money that becomes real
  const std::string externalId          = request.settlement_id().value(); // idempotency: "wallet:{bonus}:settle:{externalId}"
  const bool completed                  = request.completed();
  const std::optional<Funds> cashoutCap = fundsOf(request.cashout_cap()); // freespin mode: the cap, frozen now
  if (!allIn(owner.unit, {balance, cashoutCap}))
  {
    return R::fail(notInBonusUnit());
  }
  const Amount bonusBalance = balance->amount;
  const WalletKeys k        = walletKeys(owner.player, owner.unit, owner.bonusId);
  const AccountKey avail    = available(owner.player, owner.unit);
  const AccountKey lost     = forfeit(owner.unit);
  const AccountKey expense  = houseKey(AccountType::HouseBonusExpense, owner.unit, campaign);
  const auto planner        = [completed, cashoutCap, bonusBalance, k, avail, lost, expense](const BalanceView& v) noexcept
  {
    const BonusState state = stateOf(v, k);
    if (state == BonusState::NotActive)
    {
      return Plan::rejected("the bonus is not active");
    }
    if (state == BonusState::Cancelled || (state == BonusState::Completed && !completed))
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
    if (!completed)
    {
      Plan p{
        .transfers  = unlock,
        .closeAfter = {k.winnings, k.restricted, k.live, k.allowance},
      };
      p.transfers.push_back(move(k.winnings, lost, held));
      p.transfers.push_back(move(k.allowance, k.allowanceSource, v.balance(k.allowance)));
      return p;
    }
    const Amount frozenCap    = cashoutCap && cashoutCap->amount > 0 ? cashoutCap->amount : 0;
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
                      .idempotencyKey = "wallet:" + owner.bonusId + ":settle:" + externalId,
                      .links          = {link(LinkType::Bonus, owner.bonusId), link(LinkType::Campaign, campaign)},
                      .reads          = walletReads(k, {avail, lost, expense}),
                      .planner        = planner,
                      .plannerInput   = std::to_string(bonusBalance) + ";" + (completed ? "completed" : "cancelled") + ";" +
                                      (cashoutCap ? std::to_string(cashoutCap->amount) : ""),
                    }));
}

} // namespace ledger::templates::casino
