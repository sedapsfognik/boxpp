#include "CasinoRolledBackValidator.hpp"
#include "CasinoShared.hpp"
#include "RolledBackValidator.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/templates/Chart.hpp"

#include <algorithm>
#include <map>
#include <string>

namespace ledger::templates::casino
{

std::vector<RolledBack> legsOf(const JournalEntryData& entry, const std::function<std::optional<Account>(const AccountId&)>& accountOf) noexcept
{
  std::vector<RolledBack> legs;
  if (!accountOf)
  {
    return legs; // nothing names the accounts
  }
  for (const auto& t : entry.transfers())
  {
    const auto fromAccount = accountOf(t.from_account_id());
    const auto toAccount   = accountOf(t.to_account_id());
    if (!fromAccount || !toAccount)
    {
      continue;
    }
    const bool fromAggregator = fromAccount->type_id() == AccountType::CasinoAggregatorClearing;
    const bool toAggregator   = toAccount->type_id() == AccountType::CasinoAggregatorClearing;
    if (fromAggregator == toAggregator)
    {
      continue;
    }
    // A win moved money to the player-side account (> 0), a stake from it (< 0). A transfer's amount
    // is at least 1, so neither is 0.
    const auto toPlayer = NonZeroCents::create(fromAggregator ? +t.amount() : -t.amount());
    if (!toPlayer.value)
    {
      continue;
    }
    legs.push_back(certain(RolledBackValidator::create({
                             .type_id   = fromAggregator ? toAccount->type_id() : fromAccount->type_id(),
                             .to_player = *toPlayer.value,
                           }),
                           "a casino rollback leg"));
  }
  return legs;
}

namespace
{

using Line = Result<std::optional<TransferLine>>; // a planner's transfer: none for 0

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
  const CasinoRound round = CasinoRolledBackValidator::toCasinoRound(request);
  const auto key          = roundKey(round);
  if (!key.value)
  {
    return R::fail(key.error);
  }
  const MoneyConfig& moneyConfig = request.money_config();
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account debtAccount      = playerDebtAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  const Account forfeitAccount   = houseBonusForfeitAccount(moneyConfig);
  // The wallet of the bonus the round names, if it names one.
  const std::optional<CasinoWallet> wallet =
    round.bonus_id() ? std::optional<CasinoWallet>(walletOf(round.player_id(), moneyConfig, *round.bonus_id())) : std::nullopt;
  const std::vector<JournalEntryLink> links = [&round, &request]() noexcept
  {
    std::vector<JournalEntryLink> out = roundLinks(round);
    for (const auto& target : request.target_tx_ids())
    {
      if (target == round.aggregator_tx_id())
      {
        continue;
      }
      out.push_back(aggregatorTxLink(target));
    }
    return out;
  }();

  std::map<AccountType, Amount> stakes; // positive amounts per player-side account type
  std::map<AccountType, Amount> wins;
  std::string input;
  bool overflow = false; // legs whose amounts don't fit an Amount: the rollback is refused
  for (const auto& leg : legs)
  {
    const Amount toPlayer = +leg.to_player();
    const auto size       = toPlayer < 0 ? checked::neg(toPlayer) : std::optional<Amount>(toPlayer);
    Amount& sum           = (toPlayer < 0 ? stakes : wins).try_emplace(leg.type_id(), 0).first->second;
    const auto next       = size ? checked::add(sum, *size) : std::nullopt;
    overflow              = overflow || !next;
    sum                   = next.value_or(sum);
    input += std::to_string(ledger_api::toInt(leg.type_id())) + ":" + std::to_string(toPlayer) + ";";
  }

  const auto planner = [stakes, wins, overflow, wallet, availableAccount, debtAccount, clearingAccount, forfeitAccount](const BalanceView& v) noexcept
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
    if (walletLegs && !wallet)
    {
      return rejected("the targets belong to a casino bonus: name it");
    }
    const BonusState state = wallet ? stateOf(v, *wallet) : BonusState::NotActive;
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
    const Amount paid        = wallet && heldStakes > 0 && state == BonusState::Completed ? std::min(heldStakes, v.balance(wallet->allowance())) : 0;
    const Amount toAvailable = sumOf(stakes, AccountType::PlayerAvailable) - sumOf(wins, AccountType::PlayerAvailable) + (active ? 0 : depositStakes + paid);
    const Amount owed        = toAvailable < 0 ? -toAvailable : 0;
    const Amount taken       = std::min(owed, std::max<Amount>(0, v.balance(availableAccount)));
    const Line none          = Line::of(std::nullopt); // a wallet's transfer without a wallet: its amounts are 0
    return moves({
      wallet && active ? transferIfAny(clearingAccount, wallet->restricted(), depositStakes) : none,
      wallet && active ? transferIfAny(clearingAccount, wallet->winnings(), heldStakes) : none,
      wallet ? transferIfAny(wallet->allowance(), wallet->allowance_source(), paid) : none,
      transferIfAny(clearingAccount, forfeitAccount, active ? 0 : heldStakes - paid),
      wallet ? transferIfAny(active ? wallet->winnings() : forfeitAccount, clearingAccount, heldWins) : none,
      transferIfAny(forfeitAccount, clearingAccount, sumOf(wins, AccountType::HouseBonusForfeit)),
      transferIfAny(clearingAccount, availableAccount, std::max<Amount>(0, toAvailable)),
      transferIfAny(availableAccount, clearingAccount, taken), // what available holds of a debt; the rest becomes player_debt
      transferIfAny(debtAccount, clearingAccount, owed - taken),
    });
  };
  return spec(
    {
      .template_id      = JournalTemplate::CasinoRolledBack,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = links,
      .reads            = wallet ? walletReads(*wallet, {availableAccount, debtAccount, clearingAccount, forfeitAccount})
                                 : std::vector<Account>{availableAccount, debtAccount, clearingAccount, forfeitAccount},
      .planner_input    = input,
      .acts_on          = targetEntries,
    },
    planner);
}

} // namespace ledger::templates::casino
