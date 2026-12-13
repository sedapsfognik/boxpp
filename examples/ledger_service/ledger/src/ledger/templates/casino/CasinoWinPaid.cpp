#include "CasinoShared.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "ledger/templates/Chart.hpp"

#include <algorithm>
#include <string>

namespace ledger::templates::casino
{

namespace
{

// A win on a bonus: held while it is live, paid within the allowance after a completion (the rest
// forfeited), forfeited after a cancel.
R bonusWin(const CasinoRound& round, const FundsOrZero& funds, const RefId& bonusId) noexcept
{
  const auto key = roundKey(round);
  if (!key.value)
  {
    return R::fail(key.error);
  }
  const MoneyConfig moneyConfig  = moneyConfigOf(funds);
  const CasinoWallet wallet      = walletOf(round.player_id(), moneyConfig, bonusId);
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  const Account forfeitAccount   = houseBonusForfeitAccount(moneyConfig);
  const Amount amount            = +funds.amount();
  const auto planner             = [amount, wallet, availableAccount, clearingAccount, forfeitAccount](const BalanceView& v) noexcept
  {
    switch (stateOf(v, wallet))
    {
      case BonusState::Active:
        return moves({transferIfAny(clearingAccount, wallet.winnings(), amount)});
      case BonusState::Completed:
      {
        const Amount paid = std::min(amount, v.balance(wallet.allowance()));
        return moves({transferIfAny(clearingAccount, availableAccount, paid),
                      transferIfAny(wallet.allowance(), wallet.allowance_source(), paid),
                      transferIfAny(clearingAccount, forfeitAccount, amount - paid)});
      }
      case BonusState::Cancelled:
        return moves({transferIfAny(clearingAccount, forfeitAccount, amount)});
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
      .links            = roundLinks(round),
      .reads            = walletReads(wallet, {availableAccount, clearingAccount, forfeitAccount}),
      .planner_input    = std::to_string(funds.amount().value()),
    },
    planner);
}

} // namespace

R winPaid(const CasinoWinPaid& request) noexcept
{
  const CasinoRound round = CasinoWinPaidValidator::toCasinoRound(request);
  if (const auto& bonusId = round.bonus_id())
  {
    return bonusWin(round, request.funds(), *bonusId);
  }
  const auto key = roundKey(round);
  if (!key.value)
  {
    return R::fail(key.error);
  }
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  if (request.funds().amount() == 0)
  {
    // A lost round: accepted, nothing moves (NothingToPost).
    return spec(
      {
        .template_id      = JournalTemplate::CasinoWinPaid,
        .template_version = chart::version1(),
        .reason_id        = round.reason_id(),
        .idempotency_key  = *key.value,
        .links            = roundLinks(round),
        .reads            = {availableAccount},
        .planner_input    = "zero",
      },
      [](const BalanceView&) noexcept
      {
        return planned({});
      });
  }
  const auto win = transfer(clearingAccount, availableAccount, +request.funds().amount());
  if (!win.value)
  {
    return R::fail(win.error);
  }
  return spec({
    .template_id      = JournalTemplate::CasinoWinPaid,
    .template_version = chart::version1(),
    .reason_id        = round.reason_id(),
    .idempotency_key  = *key.value,
    .links            = roundLinks(round),
    .transfers        = {*win.value},
  });
}

} // namespace ledger::templates::casino
