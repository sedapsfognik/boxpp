#include "CasinoBetPlacedValidator.hpp"
#include "CasinoShared.hpp"
#include "ledger/templates/Chart.hpp"

#include <algorithm>
#include <string>

namespace ledger::templates::casino
{

namespace
{

// A stake on a live bonus: its deposit first, then available, then held winnings.
R bonusBet(const CasinoRound& round, const Funds& stake, const bool partial, const RefId& bonusId) noexcept
{
  const auto key = roundKey(round);
  if (!key.value)
  {
    return R::fail(key.error);
  }
  const MoneyConfig moneyConfig  = moneyConfigOf(stake);
  const CasinoWallet wallet      = walletOf(round.player_id(), moneyConfig, bonusId);
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  const Amount stakeAmount       = +stake.amount();
  const auto planner             = [stakeAmount, partial, wallet, availableAccount, clearingAccount](const BalanceView& v) noexcept
  {
    if (stateOf(v, wallet) != BonusState::Active)
    {
      return rejected("the bonus is not active");
    }
    const Amount principal = v.balance(wallet.restricted());
    const Amount free      = std::max<Amount>(0, v.balance(availableAccount));
    const Amount held      = v.balance(wallet.winnings());
    // Three balances can add up past int64; the stake can't, so the minimum fits.
    const __int128 spendable = static_cast<__int128>(principal) + free + held;
    const Amount wanted      = partial ? static_cast<Amount>(std::min<__int128>(stakeAmount, spendable)) : stakeAmount;
    if (wanted == 0)
    {
      return rejected("no money for the stake");
    }
    const Amount fromPrincipal = std::min(wanted, principal);
    const Amount fromFree      = std::min(wanted - fromPrincipal, free);
    const Amount fromHeld      = std::min(wanted - fromPrincipal - fromFree, held);
    const Amount rest          = wanted - fromPrincipal - fromFree - fromHeld;
    return moves({transferIfAny(wallet.restricted(), clearingAccount, fromPrincipal),
                  transferIfAny(availableAccount, clearingAccount, fromFree + rest), // short: the engine refuses
                  transferIfAny(wallet.winnings(), clearingAccount, fromHeld)});
  };
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = roundLinks(round),
      .reads            = walletReads(wallet, {availableAccount, clearingAccount}),
      .planner_input    = std::to_string(stake.amount().value()) + (partial ? ";partial" : ""),
    },
    planner);
}

} // namespace

R betPlaced(const CasinoBetPlaced& request) noexcept
{
  const CasinoRound round = CasinoBetPlacedValidator::toCasinoRound(request);
  const bool partial      = request.partial().value_or(false);
  if (const auto& bonusId = round.bonus_id())
  {
    return bonusBet(round, request.stake(), partial, *bonusId);
  }
  const auto key = roundKey(round);
  if (!key.value)
  {
    return R::fail(key.error);
  }
  const MoneyConfig moneyConfig  = moneyConfigOf(request.stake());
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  const std::string input =
    std::to_string(round.player_id().value()) + ";" + round.aggregator_id().value() + ";" + std::to_string(request.stake().amount().value());
  if (!partial)
  {
    return spec({
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = roundLinks(round),
      .transfers        = {transfer(availableAccount, clearingAccount, request.stake().amount())},
      .planner_input    = input,
    });
  }
  const Amount stake = +request.stake().amount();
  return spec(
    {
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = roundLinks(round),
      .reads            = {availableAccount, clearingAccount},
      .planner_input    = input + ";partial",
    },
    [availableAccount, clearingAccount, stake](const BalanceView& v) noexcept
    {
      const Amount taken = std::min(stake, std::max<Amount>(0, v.balance(availableAccount)));
      return taken == 0 ? rejected("no money for the stake") : moves({transferIfAny(availableAccount, clearingAccount, taken)});
    });
}

} // namespace ledger::templates::casino
