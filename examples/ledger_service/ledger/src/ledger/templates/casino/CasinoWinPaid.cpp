#include "CasinoWinPaidValidator.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/casino/CasinoRounds.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/casino/CasinoWallets.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"

#include <algorithm>
#include <string>

namespace ledger::templates::casino
{

namespace
{

// A win on a bonus: held while it is live, paid within the allowance after a completion (the rest
// forfeited), forfeited after a cancel.
Result<JournalEntrySpec> bonusWin(const CasinoRound& round, const FundsOrZero& funds, const RefId& bonusId) noexcept
{
  const auto key = roundKey(round);
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const MoneyConfig moneyConfig  = moneyConfigOf(funds);
  const CasinoWallet wallet      = walletOf(round.player_id(), moneyConfig, bonusId);
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  const Account forfeitAccount   = houseBonusForfeitAccount(moneyConfig);
  const Amount amount            = +funds.amount();
  const auto planner             = [amount, wallet, availableAccount, clearingAccount, forfeitAccount](const BalanceView& balances) noexcept
  {
    switch (stateOf(balances, wallet))
    {
      case CasinoBonusState::Active:
        return moves({transferIfAny(clearingAccount, wallet.winnings(), amount)});
      case CasinoBonusState::Completed:
      {
        const Amount paid = std::min(amount, balances.balance(wallet.allowance()));
        return moves({transferIfAny(clearingAccount, availableAccount, paid),
                      transferIfAny(wallet.allowance(), wallet.allowance_source(), paid),
                      transferIfAny(clearingAccount, forfeitAccount, amount - paid)});
      }
      case CasinoBonusState::Cancelled:
        return moves({transferIfAny(clearingAccount, forfeitAccount, amount)});
      default:
        return rejected("the bonus is not active");
    }
  };
  return journalEntrySpec(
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

Result<JournalEntrySpec> winPaid(const CasinoWinPaid& request) noexcept
{
  const CasinoRound round = CasinoWinPaidValidator::toCasinoRound(request);
  if (const auto& bonusId = round.bonus_id())
  {
    return bonusWin(round, request.funds(), *bonusId);
  }
  const auto key = roundKey(round);
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  if (request.funds().amount() == 0)
  {
    // A lost round: accepted, nothing moves (NothingToPost).
    return journalEntrySpec(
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
    return Result<JournalEntrySpec>::fail(win.error);
  }
  return journalEntrySpec({
    .template_id      = JournalTemplate::CasinoWinPaid,
    .template_version = chart::version1(),
    .reason_id        = round.reason_id(),
    .idempotency_key  = *key.value,
    .links            = roundLinks(round),
    .transfers        = {*win.value},
  });
}

} // namespace ledger::templates::casino
