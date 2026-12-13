#include "ledger/templates/casino.h"

#include "CasinoBetPlacedValidator.hpp"
#include "CasinoRolledBackValidator.hpp"
#include "CasinoRound.hpp"
#include "CasinoWallet.hpp"
#include "CasinoWalletValidator.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "RolledBackValidator.hpp"
#include "generated/cpp/enums/CasinoBonusState.hpp"
#include "generated/cpp/types/RefId.hpp"
#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <map>
#include <string>

namespace ledger::templates::casino
{

namespace
{

using R          = Result<JournalEntrySpec>;
using Line       = Result<std::optional<TransferLine>>; // a planner's transfer: none for 0
using BonusState = ledger_api::CasinoBonusState;
using ledger_api::RefId;

// The first error among the parts a template built: what it refuses with when one wasn't built.
template<class... T>
std::string firstError(const Result<T>&... parts) noexcept
{
  std::optional<std::string> error;
  ((error = error ? error : (parts.ok() ? std::nullopt : std::optional<std::string>(parts.error))), ...);
  return error.value_or("invalid");
}

Result<IdempotencyKey> idempotencyKey(const std::string& key) noexcept
{
  return made(IdempotencyKey::create(key));
}

Result<Account> available(const PlayerId& player, const MoneyConfig& money) noexcept
{
  return playerAccount(AccountType::PlayerAvailable, player, money);
}

Result<Account> forfeit(const MoneyConfig& money) noexcept
{
  return houseAccount(AccountType::HouseBonusForfeit, money);
}

// The aggregator's clearing account (its ref: the aggregator).
Result<Account> aggregator(const CasinoRound& round, const MoneyConfig& money) noexcept
{
  return houseAccount(AccountType::CasinoAggregatorClearing, money, round.aggregator_id().value());
}

// A deposit's reservation, player_bonus_deposit(deposit): it becomes a bonus's principal.
Result<Account> reservation(const PlayerId& player, const MoneyConfig& money, const boxpp::Uuid& deposit) noexcept
{
  return playerAccount(AccountType::PlayerBonusDeposit, player, money, deposit.value());
}

// A round's callback (CasinoBetPlaced, CasinoWinPaid, CasinoRolledBack: a CasinoRound) is keyed by
// the callback id and linked to the round, the callback and the bonus that owns the round, if any.
Result<IdempotencyKey> roundKey(const CasinoRound& round) noexcept
{
  return idempotencyKey("casino:" + round.aggregator_tx_id().value());
}

Result<std::vector<JournalEntryLink>> roundLinks(const CasinoRound& round) noexcept
{
  const std::string& roundId = round.round_id().value();
  const std::string& txId    = round.aggregator_tx_id().value();
  return round.bonus_id()
           ? all<JournalEntryLink>({link(LinkType::GameRound, roundId), link(LinkType::AggregatorTx, txId), link(LinkType::Bonus, round.bonus_id()->value())})
           : all<JournalEntryLink>({link(LinkType::GameRound, roundId), link(LinkType::AggregatorTx, txId)});
}

} // namespace

MoneyConfig allowanceMoneyConfig(const MoneyConfig& money) noexcept
{
  return moneyOf(MoneyType::Allowance, money.currency_id());
}

MoneyConfig slotMoneyConfig(const Currency currency) noexcept
{
  return moneyOf(MoneyType::BonusSlot, currency);
}

namespace
{

// A bonus's wallet: its player, the unit of its money (every Funds passed with it must be in it) and
// the bonus.
Result<CasinoWallet> walletOf(const PlayerId& player, const MoneyConfig& money, const RefId& bonus) noexcept
{
  const MoneyConfig allowance = allowanceMoneyConfig(money);
  const MoneyConfig slot      = slotMoneyConfig(money.currency_id());
  const auto accounts         = all<Account>({
    playerAccount(AccountType::PlayerBonusDeposit, player, money, bonus.value()),
    playerAccount(AccountType::PlayerBonusWinnings, player, money, bonus.value()),
    playerAccount(AccountType::BonusAllowance, player, allowance, bonus.value()),
    houseAccount(AccountType::BonusControlSource, allowance),
    playerAccount(AccountType::BonusLive, player, slot, bonus.value()),
    playerAccount(AccountType::BonusLiveSlot, player, slot),
    houseAccount(AccountType::BonusControlSource, slot),
  });
  if (!accounts.value)
  {
    return Result<CasinoWallet>::fail(accounts.error);
  }
  // Seven accounts in, seven out: .at() can't miss.
  return made(CasinoWalletValidator::create({
    .restricted       = accounts.value->at(0),
    .winnings         = accounts.value->at(1),
    .allowance        = accounts.value->at(2),
    .allowance_source = accounts.value->at(3),
    .live             = accounts.value->at(4),
    .slot             = accounts.value->at(5),
    .slot_source      = accounts.value->at(6),
  }));
}

// The wallet of the bonus a round names, if it names one.
Result<std::optional<CasinoWallet>> walletIfAny(const CasinoRound& round, const MoneyConfig& money) noexcept
{
  using W = Result<std::optional<CasinoWallet>>;
  if (!round.bonus_id())
  {
    return W::of(std::nullopt);
  }
  const auto wallet = walletOf(round.player_id(), money, *round.bonus_id());
  return wallet.value ? W::of(*wallet.value) : W::fail(wallet.error);
}

// The wallet's accounts, then `more`.
std::vector<Account> walletReads(const CasinoWallet& w, std::initializer_list<Account> more = {}) noexcept
{
  std::vector<Account> reads{w.restricted(), w.winnings(), w.allowance(), w.allowance_source(), w.live(), w.slot(), w.slot_source()};
  reads.insert(reads.end(), more.begin(), more.end());
  return reads;
}

bool inMoneyConfig(const MoneyConfig& money, const std::optional<Funds>& funds) noexcept
{
  return !funds || moneyOf(*funds) == money;
}

std::string notInBonusMoneyConfig() noexcept
{
  return "the amounts must be in the bonus's money type and currency";
}

BonusState stateOf(const BalanceView& v, const CasinoWallet& w) noexcept
{
  if (v.status(w.live()) != AccountStatus::Open)
  {
    return v.status(w.allowance()) == AccountStatus::Open ? BonusState::Completed : BonusState::Cancelled;
  }
  return v.balance(w.live()) == 1 ? BonusState::Active : BonusState::NotActive;
}

R bonusBet(const CasinoRound& round, const Funds& stake, const bool partial, const RefId& bonus) noexcept
{
  const MoneyConfig money = moneyOf(stake);
  const auto wallet       = walletOf(round.player_id(), money, bonus);
  const auto avail        = available(round.player_id(), money);
  const auto clearing     = aggregator(round, money);
  const auto key          = roundKey(round);
  const auto links        = roundLinks(round);
  if (!wallet.value || !avail.value || !clearing.value || !key.value || !links.value)
  {
    return R::fail(firstError(wallet, avail, clearing, key, links));
  }
  const auto planner = [stakeAmount = stake.amount().value(), partial, w = *wallet.value, a = *avail.value, c = *clearing.value](const BalanceView& v) noexcept
  {
    if (stateOf(v, w) != BonusState::Active)
    {
      return rejected("the bonus is not active");
    }
    const Amount principal = v.balance(w.restricted());
    const Amount free      = std::max<Amount>(0, v.balance(a));
    const Amount held      = v.balance(w.winnings());
    // Three balances can add up past int64; the stake can't, so the minimum fits.
    const __int128 spendable = static_cast<__int128>(principal) + free + held;
    const Amount wanted      = partial ? static_cast<Amount>(std::min<__int128>(stakeAmount, spendable)) : stakeAmount;
    if (wanted == 0)
    {
      return rejected("no money for the stake");
    }
    const Amount fromPrinc = std::min(wanted, principal);
    const Amount fromFree  = std::min(wanted - fromPrinc, free);
    const Amount fromHeld  = std::min(wanted - fromPrinc - fromFree, held);
    const Amount rest      = wanted - fromPrinc - fromFree - fromHeld;
    return moves({transferIfAny(w.restricted(), c, fromPrinc),
                  transferIfAny(a, c, fromFree + rest), // short: the engine refuses
                  transferIfAny(w.winnings(), c, fromHeld)});
  };
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .reads            = walletReads(*wallet.value, {*avail.value, *clearing.value}),
      .planner_input    = std::to_string(stake.amount().value()) + (partial ? ";partial" : ""),
    },
    planner);
}

R bonusWin(const CasinoRound& round, const FundsOrZero& funds, const RefId& bonus) noexcept
{
  const MoneyConfig money = moneyOf(funds);
  const auto wallet       = walletOf(round.player_id(), money, bonus);
  const auto avail        = available(round.player_id(), money);
  const auto clearing     = aggregator(round, money);
  const auto lost         = forfeit(money);
  const auto key          = roundKey(round);
  const auto links        = roundLinks(round);
  if (!wallet.value || !avail.value || !clearing.value || !lost.value || !key.value || !links.value)
  {
    return R::fail(firstError(wallet, avail, clearing, lost, key, links));
  }
  const auto planner =
    [amount = funds.amount().value(), w = *wallet.value, a = *avail.value, c = *clearing.value, l = *lost.value](const BalanceView& v) noexcept
  {
    switch (stateOf(v, w))
    {
      case BonusState::Active:
        return moves({transferIfAny(c, w.winnings(), amount)});
      case BonusState::Completed:
      {
        const Amount paid = std::min(amount, v.balance(w.allowance()));
        return moves({transferIfAny(c, a, paid), transferIfAny(w.allowance(), w.allowance_source(), paid), transferIfAny(c, l, amount - paid)});
      }
      case BonusState::Cancelled:
        return moves({transferIfAny(c, l, amount)});
      default:
        return rejected("the bonus is not active");
    }
  };
  return spec(
    {
      .template_id      = JournalTemplate::CasinoWinPaid,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .reads            = walletReads(*wallet.value, {*avail.value, *clearing.value, *lost.value}),
      .planner_input    = std::to_string(funds.amount().value()),
    },
    planner);
}

} // namespace

R betPlaced(const CasinoBetPlaced& request) noexcept
{
  const CasinoRound round = CasinoBetPlacedValidator::toCasinoRound(request);
  const bool partial      = request.partial().value_or(false);
  if (const auto& bonus = round.bonus_id())
  {
    return bonusBet(round, request.stake(), partial, *bonus);
  }
  const MoneyConfig money = moneyOf(request.stake());
  const Amount stake      = request.stake().amount().value();
  const auto avail        = available(round.player_id(), money);
  const auto clearing     = aggregator(round, money);
  const auto key          = roundKey(round);
  const auto links        = roundLinks(round);
  if (!avail.value || !clearing.value || !key.value || !links.value)
  {
    return R::fail(firstError(avail, clearing, key, links));
  }
  const std::string input = std::to_string(round.player_id().value()) + ";" + round.aggregator_id().value() + ";" + std::to_string(stake);
  if (!partial)
  {
    const auto bet = transfer(*avail.value, *clearing.value, stake);
    if (!bet.value)
    {
      return R::fail(bet.error);
    }
    return spec({
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .transfers        = {*bet.value},
      .planner_input    = input,
    });
  }
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .reads            = {*avail.value, *clearing.value},
      .planner_input    = input + ";partial",
    },
    [a = *avail.value, c = *clearing.value, stake](const BalanceView& v) noexcept
    {
      const Amount taken = std::min(stake, std::max<Amount>(0, v.balance(a)));
      return taken == 0 ? rejected("no money for the stake") : moves({transferIfAny(a, c, taken)});
    });
}

R winPaid(const CasinoWinPaid& request) noexcept
{
  const CasinoRound round = CasinoWinPaidValidator::toCasinoRound(request);
  if (const auto& bonus = round.bonus_id())
  {
    return bonusWin(round, request.funds(), *bonus);
  }
  const MoneyConfig money = moneyOf(request.funds());
  const Amount amount     = request.funds().amount().value();
  const auto avail        = available(round.player_id(), money);
  const auto clearing     = aggregator(round, money);
  const auto key          = roundKey(round);
  const auto links        = roundLinks(round);
  if (!avail.value || !clearing.value || !key.value || !links.value)
  {
    return R::fail(firstError(avail, clearing, key, links));
  }
  if (amount == 0)
  {
    // A lost round: accepted, nothing moves (NothingToPost).
    return spec(
      {
        .template_id      = JournalTemplate::CasinoWinPaid,
        .template_version = chart::version1(),
        .reason_id        = round.reason_id(),
        .idempotency_key  = *key.value,
        .links            = *links.value,
        .reads            = {*avail.value},
        .planner_input    = "zero",
      },
      [](const BalanceView&) noexcept
      {
        return planned({});
      });
  }
  const auto win = transfer(*clearing.value, *avail.value, amount);
  if (!win.value)
  {
    return R::fail(win.error);
  }
  return spec({
    .template_id      = JournalTemplate::CasinoWinPaid,
    .template_version = chart::version1(),
    .reason_id        = round.reason_id(),
    .idempotency_key  = *key.value,
    .links            = *links.value,
    .transfers        = {*win.value},
  });
}

// --- Rollback ----------------------------------------------------------------------------------
std::vector<RolledBack> legsOf(const JournalEntryData& entry, const std::function<std::optional<Account>(const AccountId&)>& accountOf) noexcept
{
  std::vector<RolledBack> legs;
  if (!accountOf)
  {
    return legs; // nothing names the accounts
  }
  for (const auto& t : entry.transfers())
  {
    const auto from = accountOf(t.from_account_id());
    const auto to   = accountOf(t.to_account_id());
    if (!from || !to)
    {
      continue;
    }
    const bool fromAggregator = from->type_id() == AccountType::CasinoAggregatorClearing;
    const bool toAggregator   = to->type_id() == AccountType::CasinoAggregatorClearing;
    if (fromAggregator == toAggregator)
    {
      continue;
    }
    // A win moved money to the player-side account (> 0), a stake from it (< 0). A transfer's amount
    // is at least 1, so neither is 0.
    const auto toPlayer = NonZeroCents::create(fromAggregator ? t.amount().value() : -t.amount().value());
    if (!toPlayer.value)
    {
      continue;
    }
    legs.push_back(certain(RolledBackValidator::create({
                             .type_id   = fromAggregator ? to->type_id() : from->type_id(),
                             .to_player = *toPlayer.value,
                           }),
                           "a casino rollback leg"));
  }
  return legs;
}

namespace
{

// The first player-side account type of `sums` a rollback can't return: a stake comes back to
// available, the bonus's deposit or held winnings (or the forfeit); a win goes back from available,
// held winnings or the forfeit.
std::optional<AccountType> unknownLeg(const std::map<AccountType, Amount>& sums, const bool stakes) noexcept
{
  for (const auto& sum : sums)
  {
    const AccountType type = sum.first;
    const bool known       = type == AccountType::PlayerAvailable || type == AccountType::HouseBonusForfeit || type == AccountType::PlayerBonusWinnings ||
                       (stakes && type == AccountType::PlayerBonusDeposit);
    if (!known)
    {
      return type;
    }
  }
  return std::nullopt;
}

Amount sumOf(const std::map<AccountType, Amount>& sums, const AccountType type) noexcept
{
  const auto it = sums.find(type);
  return it == sums.end() ? Amount{0} : it->second;
}

} // namespace

R rolledBack(const CasinoRolledBack& request, const std::vector<RolledBack>& legs, const std::vector<JournalEntryId>& targetEntries) noexcept
{
  const CasinoRound round  = CasinoRolledBackValidator::toCasinoRound(request);
  const MoneyConfig& money = request.money_config();
  const auto avail         = available(round.player_id(), money);
  const auto debt          = playerAccount(AccountType::PlayerDebt, round.player_id(), money);
  const auto clearing      = aggregator(round, money);
  const auto lost          = forfeit(money);
  const auto wallet        = walletIfAny(round, money);
  const auto key           = roundKey(round);
  const auto links         = [&round, &request]() noexcept
  {
    const auto own = roundLinks(round);
    if (!own.value)
    {
      return own;
    }
    std::vector<JournalEntryLink> out = *own.value;
    for (const auto& target : request.target_tx_ids())
    {
      if (target == round.aggregator_tx_id())
      {
        continue;
      }
      const auto targetLink = link(LinkType::AggregatorTx, target.value());
      if (!targetLink.value)
      {
        return Result<std::vector<JournalEntryLink>>::fail(targetLink.error);
      }
      out.push_back(*targetLink.value);
    }
    return Result<std::vector<JournalEntryLink>>::of(out);
  }();
  if (!avail.value || !debt.value || !clearing.value || !lost.value || !wallet.value || !key.value || !links.value)
  {
    return R::fail(firstError(avail, debt, clearing, lost, wallet, key, links));
  }

  std::map<AccountType, Amount> stakes; // positive amounts per player-side account type
  std::map<AccountType, Amount> wins;
  std::string input;
  bool overflow = false; // legs whose amounts don't fit an Amount: the rollback is refused
  for (const auto& leg : legs)
  {
    const Amount toPlayer = leg.to_player().value();
    const auto size       = toPlayer < 0 ? checked::neg(toPlayer) : std::optional<Amount>(toPlayer);
    Amount& sum           = (toPlayer < 0 ? stakes : wins).try_emplace(leg.type_id(), 0).first->second;
    const auto next       = size ? checked::add(sum, *size) : std::nullopt;
    overflow              = overflow || !next;
    sum                   = next.value_or(sum);
    input += std::to_string(ledger_api::toInt(leg.type_id())) + ":" + std::to_string(toPlayer) + ";";
  }

  const auto planner =
    [stakes, wins, overflow, w = *wallet.value, a = *avail.value, d = *debt.value, c = *clearing.value, l = *lost.value](const BalanceView& v) noexcept
  {
    if (overflow)
    {
      return rejected("the targets' amounts overflow");
    }
    for (const auto& unknown : {unknownLeg(stakes, true), unknownLeg(wins, false)})
    {
      if (unknown)
      {
        return rejected("a target moved money this rollback can't return (account type " + ledger_api::toStringStd(*unknown) + "): reverse it instead");
      }
    }
    const Amount depositStakes = sumOf(stakes, AccountType::PlayerBonusDeposit);
    const Amount heldStakes    = sumOf(stakes, AccountType::PlayerBonusWinnings);
    const Amount heldWins      = sumOf(wins, AccountType::PlayerBonusWinnings);
    const bool walletLegs      = depositStakes + heldStakes + heldWins > 0;
    if (walletLegs && !w)
    {
      return rejected("the targets belong to a casino bonus: name it");
    }
    const BonusState state = w ? stateOf(v, *w) : BonusState::NotActive;
    if (walletLegs && state == BonusState::NotActive)
    {
      return rejected("the bonus is not active");
    }
    if (heldWins > 0 && state == BonusState::Completed)
    {
      return rejected("the win was settled with a completed bonus: needs review");
    }
    const bool active = state == BonusState::Active;
    // Once the bonus settled, its principal comes back free, and what stakes took from held winnings
    // is paid within the allowance after a completion (the rest forfeited).
    const Amount paid        = w && heldStakes > 0 && state == BonusState::Completed ? std::min(heldStakes, v.balance(w->allowance())) : 0;
    const Amount toAvailable = sumOf(stakes, AccountType::PlayerAvailable) - sumOf(wins, AccountType::PlayerAvailable) + (active ? 0 : depositStakes + paid);
    const Amount owed        = toAvailable < 0 ? -toAvailable : 0;
    const Amount taken       = std::min(owed, std::max<Amount>(0, v.balance(a)));
    const Line none          = Line::of(std::nullopt); // a wallet's transfer without a wallet: its amounts are 0
    return moves({
      w && active ? transferIfAny(c, w->restricted(), depositStakes) : none,
      w && active ? transferIfAny(c, w->winnings(), heldStakes) : none,
      w ? transferIfAny(w->allowance(), w->allowance_source(), paid) : none,
      transferIfAny(c, l, active ? 0 : heldStakes - paid),
      w ? transferIfAny(active ? w->winnings() : l, c, heldWins) : none,
      transferIfAny(l, c, sumOf(wins, AccountType::HouseBonusForfeit)),
      transferIfAny(c, a, std::max<Amount>(0, toAvailable)),
      transferIfAny(a, c, taken), // what available holds of a debt; the rest becomes player_debt
      transferIfAny(d, c, owed - taken),
    });
  };
  return spec(
    {
      .template_id      = JournalTemplate::CasinoRolledBack,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .reads            = *wallet.value ? walletReads(**wallet.value, {*avail.value, *debt.value, *clearing.value, *lost.value})
                                        : std::vector<Account>{*avail.value, *debt.value, *clearing.value, *lost.value},
      .planner_input    = input,
      .acts_on          = targetEntries,
    },
    planner);
}

// --- The bonus wallet --------------------------------------------------------------------------

R depositReserved(const CasinoDepositReserved& request) noexcept
{
  const MoneyConfig money    = moneyOf(request.funds());
  const std::string& deposit = request.deposit_id().value();
  const auto reserve =
    transfer(available(request.player_id(), money), reservation(request.player_id(), money, request.deposit_id()), request.funds().amount().value());
  const auto key     = idempotencyKey("casino-deposit:" + deposit + ":reserve");
  const auto payment = link(LinkType::PaymentTransaction, deposit);
  if (!reserve.value || !key.value || !payment.value)
  {
    return R::fail(firstError(reserve, key, payment));
  }
  return spec({
    .template_id      = JournalTemplate::CasinoDepositReserved,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::CasinoDepositReserved,
    .idempotency_key  = *key.value,
    .links            = {*payment.value},
    .transfers        = {*reserve.value},
  });
}

R depositReleased(const CasinoDepositReleased& request) noexcept
{
  const MoneyConfig& money   = request.money_config();
  const std::string& deposit = request.deposit_id().value();
  const auto reserved        = reservation(request.player_id(), money, request.deposit_id());
  const auto avail           = available(request.player_id(), money);
  const auto key             = idempotencyKey("casino-deposit:" + deposit + ":release");
  const auto payment         = link(LinkType::PaymentTransaction, deposit);
  if (!reserved.value || !avail.value || !key.value || !payment.value)
  {
    return R::fail(firstError(reserved, avail, key, payment));
  }
  return spec(
    {
      .template_id      = JournalTemplate::CasinoDepositReleased,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::CasinoDepositReleased,
      .idempotency_key  = *key.value,
      .links            = {*payment.value},
      .reads            = {*reserved.value, *avail.value},
      .planner_input    = "release",
      .close_after      = {*reserved.value},
    },
    [r = *reserved.value, a = *avail.value](const BalanceView& v) noexcept
    {
      return v.status(r) == AccountStatus::Open ? moves({transferIfAny(r, a, v.balance(r))})
                                                : rejected("the deposit's reservation is already used by a bonus or released");
    });
}

R bonusActivated(const CasinoBonusActivated& request) noexcept
{
  const MoneyConfig& money                    = request.money_config();
  const std::optional<Funds>& cap             = request.cashout_cap(); // fixed mode: the cap; freespin mode: none, frozen at settlement
  const std::optional<boxpp::Uuid>& depositId = request.deposit_id();  // its reservation becomes the bonus's principal
  if (!inMoneyConfig(money, cap))
  {
    return R::fail(notInBonusMoneyConfig());
  }
  const std::string& bonus = request.bonus_id().value();
  const auto wallet        = walletOf(request.player_id(), money, request.bonus_id());
  const auto deposit       = [&request, &money, &depositId]() noexcept
  {
    using D = Result<std::optional<Account>>;
    if (!depositId)
    {
      return D::of(std::nullopt);
    }
    const auto reserved = reservation(request.player_id(), money, *depositId);
    return reserved.value ? D::of(*reserved.value) : D::fail(reserved.error);
  }();
  const auto key   = idempotencyKey("wallet:" + bonus + ":activate");
  const auto links = depositId ? all<JournalEntryLink>({link(LinkType::Bonus, bonus), link(LinkType::PaymentTransaction, depositId->value())})
                               : all<JournalEntryLink>({link(LinkType::Bonus, bonus)});
  if (!wallet.value || !deposit.value || !key.value || !links.value)
  {
    return R::fail(firstError(wallet, deposit, key, links));
  }
  const CasinoWallet& w                        = *wallet.value;
  const std::optional<Account>& depositAccount = *deposit.value;
  const auto transfers                         = cap ? all<TransferLine>({transfer(w.slot_source(), w.slot(), 1),
                                                                          transfer(w.slot_source(), w.live(), 1),
                                                                          transfer(w.allowance_source(), w.allowance(), cap->amount().value())})
                                                     : all<TransferLine>({transfer(w.slot_source(), w.slot(), 1), transfer(w.slot_source(), w.live(), 1)});
  if (!transfers.value)
  {
    return R::fail(transfers.error);
  }
  const auto planner = [w, depositAccount](const BalanceView& v) noexcept
  {
    if (v.status(w.live()) != AccountStatus::Open)
    {
      return rejected("the bonus already settled");
    }
    if (v.balance(w.slot()) > 0)
    {
      return rejected("another casino bonus of the player is live");
    }
    if (!depositAccount)
    {
      return planned({});
    }
    return v.status(*depositAccount) == AccountStatus::Open ? moves({transferIfAny(*depositAccount, w.restricted(), v.balance(*depositAccount))})
                                                            : rejected("the deposit's reservation was released or used by another bonus");
  };
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBonusActivated,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::CasinoBonusActivated,
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .transfers        = *transfers.value,
      .reads            = depositAccount ? walletReads(w, {*depositAccount}) : walletReads(w),
      .planner_input    = depositId ? depositId->value() : std::string(),
      .close_after      = depositAccount ? std::vector<Account>{*depositAccount} : std::vector<Account>{},
    },
    planner);
}

R bonusWinHeld(const CasinoBonusWinHeld& request) noexcept
{
  // The bonus's unit is the win's: the request names no other.
  const MoneyConfig money = moneyOf(request.funds());
  const auto wallet       = walletOf(request.player_id(), money, request.bonus_id());
  const auto avail        = available(request.player_id(), money);
  const auto bonus        = link(LinkType::Bonus, request.bonus_id().value());
  if (!wallet.value || !avail.value || !bonus.value)
  {
    return R::fail(firstError(wallet, avail, bonus));
  }
  const CasinoWallet& w = *wallet.value;
  const auto hold       = transfer(*avail.value, w.winnings(), request.funds().amount().value());
  if (!hold.value)
  {
    return R::fail(hold.error);
  }
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBonusWinHeld,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {*bonus.value},
      .transfers        = {*hold.value},
      .reads            = walletReads(w),
      .planner_input    = "hold",
    },
    [w](const BalanceView& v) noexcept
    {
      return stateOf(v, w) == BonusState::Active ? planned({}) : rejected("the bonus is not active");
    });
}

R bonusSettled(const CasinoBonusSettled& request) noexcept
{
  const MoneyConfig money         = moneyOf(request.bonus_balance()); // the casino's bonus balance being settled
  const std::optional<Funds>& cap = request.cashout_cap();            // freespin mode: the cap, frozen now
  if (!inMoneyConfig(money, cap))
  {
    return R::fail(notInBonusMoneyConfig());
  }
  const bool completed        = request.completed();
  const Amount bonusBalance   = request.bonus_balance().amount().value();
  const std::string& bonus    = request.bonus_id().value();
  const std::string& campaign = request.campaign_id().value(); // house_bonus_expense(campaign) pays the bonus money that becomes real
  const auto wallet           = walletOf(request.player_id(), money, request.bonus_id());
  const auto avail            = available(request.player_id(), money);
  const auto lost             = forfeit(money);
  const auto expense          = houseAccount(AccountType::HouseBonusExpense, money, campaign);
  const auto key              = idempotencyKey("wallet:" + bonus + ":settle:" + request.settlement_id().value());
  const auto links            = all<JournalEntryLink>({link(LinkType::Bonus, bonus), link(LinkType::Campaign, campaign)});
  if (!wallet.value || !avail.value || !lost.value || !expense.value || !key.value || !links.value)
  {
    return R::fail(firstError(wallet, avail, lost, expense, key, links));
  }
  const Amount frozenCap = cap ? cap->amount().value() : 0;
  const auto planner =
    [completed, frozenCap, bonusBalance, w = *wallet.value, a = *avail.value, l = *lost.value, e = *expense.value](const BalanceView& v) noexcept
  {
    const BonusState state = stateOf(v, w);
    if (state == BonusState::NotActive)
    {
      return rejected("the bonus is not active");
    }
    if (state == BonusState::Cancelled || (state == BonusState::Completed && !completed))
    {
      return planned({}); // a late settle of a cancelled bonus pays nothing
    }
    if (state == BonusState::Completed)
    {
      const Amount paid = std::min(bonusBalance, v.balance(w.allowance()));
      return moves({transferIfAny(e, a, paid), transferIfAny(w.allowance(), w.allowance_source(), paid)});
    }

    // Live: this settle ends it. The principal is unlocked, the bonus no longer live.
    const Amount held      = v.balance(w.winnings());
    const Amount principal = v.balance(w.restricted());
    if (!completed)
    {
      return moves(
        {
          transferIfAny(w.restricted(), a, principal),
          transferIfAny(w.live(), w.slot_source(), 1),
          transferIfAny(w.slot(), w.slot_source(), 1),
          transferIfAny(w.winnings(), l, held),
          transferIfAny(w.allowance(), w.allowance_source(), v.balance(w.allowance())),
        },
        {w.winnings(), w.restricted(), w.live(), w.allowance()});
    }
    const Amount allowance    = v.balance(w.allowance()) + frozenCap;
    const Amount released     = std::min(held + bonusBalance, allowance);
    const Amount realReleased = std::min(held, released);
    const Amount bonusCredit  = released - realReleased;
    return moves(
      {
        transferIfAny(w.restricted(), a, principal),
        transferIfAny(w.live(), w.slot_source(), 1),
        transferIfAny(w.slot(), w.slot_source(), 1),
        transferIfAny(w.allowance_source(), w.allowance(), frozenCap),
        transferIfAny(w.winnings(), a, realReleased),
        transferIfAny(w.winnings(), l, held - realReleased),
        transferIfAny(e, a, bonusCredit),
        transferIfAny(w.allowance(), w.allowance_source(), released),
      },
      {w.winnings(), w.restricted(), w.live()});
  };
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBonusSettled,
      .template_version = chart::version1(),
      .reason_id        = completed ? UpdateBalanceReason::CasinoBonusCompleted : UpdateBalanceReason::CasinoBonusForfeiture,
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .reads            = walletReads(*wallet.value, {*avail.value, *lost.value, *expense.value}),
      .planner_input = std::to_string(bonusBalance) + ";" + (completed ? "completed" : "cancelled") + ";" + (cap ? std::to_string(cap->amount().value()) : ""),
    },
    planner);
}

} // namespace ledger::templates::casino
