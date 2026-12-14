#include "CasinoBetPlacedValidator.hpp"
#include "ledger/core/Planner.hpp"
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
#include <optional>
#include <string>

namespace ledger::templates::casino
{

namespace
{

// The planner of a stake on a live bonus: its deposit first, then available, then held winnings.
// `partial`: take what the wallet holds, the casino covers the rest.
Planner stakeFromBonusWallet(
  const Amount stakeAmount, const bool partial, const CasinoWallet& wallet, const Account& availableAccount, const Account& clearingAccount) noexcept
{
  return [stakeAmount, partial, wallet, availableAccount, clearingAccount](const BalanceView& balances) noexcept
  {
    if (bonusStateOf(balances, wallet) != CasinoBonusState::Active)
    {
      return rejected("the bonus is not active");
    }
    const Amount principal = balances.balance(wallet.restricted());
    const Amount free      = std::max<Amount>(0, balances.balance(availableAccount));
    const Amount held      = balances.balance(wallet.winnings());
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
}

// The planner of a partial stake without a bonus: what available holds, up to the stake.
Planner partialStakeFromAvailable(const Amount stakeAmount, const Account& availableAccount, const Account& clearingAccount) noexcept
{
  return [stakeAmount, availableAccount, clearingAccount](const BalanceView& balances) noexcept
  {
    const Amount taken = std::min(stakeAmount, std::max<Amount>(0, balances.balance(availableAccount)));
    return taken == 0 ? rejected("no money for the stake") : moves({transferIfAny(availableAccount, clearingAccount, taken)});
  };
}

// A stake on a live bonus.
Result<JournalEntrySpec> bonusBet(const CasinoRound& round, const Funds& stake, const bool partial, const RefId& bonusId) noexcept
{
  const Result<IdempotencyKey> key = roundKey(round);
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const MoneyConfig moneyConfig  = moneyConfigOf(stake);
  const CasinoWallet wallet      = walletOf(round.player_id(), moneyConfig, bonusId);
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = roundLinks(round),
      .reads            = walletReads(wallet, {availableAccount, clearingAccount}),
      .planner_input    = std::to_string(stake.amount().value()) + (partial ? ";partial" : ""),
    },
    stakeFromBonusWallet(stake.amount().value(), partial, wallet, availableAccount, clearingAccount));
}

// A stake without a bonus: available → the aggregator; `partial`, what available holds.
Result<JournalEntrySpec> plainBet(const CasinoRound& round, const Funds& stake, const bool partial) noexcept
{
  const Result<IdempotencyKey> key = roundKey(round);
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const MoneyConfig moneyConfig  = moneyConfigOf(stake);
  const Account availableAccount = playerAvailableAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig);
  const std::string plannerInput =
    std::to_string(round.player_id().value()) + ";" + round.aggregator_id().value() + ";" + std::to_string(stake.amount().value());
  if (!partial)
  {
    return journalEntrySpec({
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = roundLinks(round),
      .transfers        = {transfer(availableAccount, clearingAccount, stake.amount())},
      .planner_input    = plannerInput,
    });
  }
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::CasinoBetPlaced,
      .template_version = chart::version1(),
      .reason_id        = round.reason_id(),
      .idempotency_key  = *key.value,
      .links            = roundLinks(round),
      .reads            = {availableAccount, clearingAccount},
      .planner_input    = plannerInput + ";partial",
    },
    partialStakeFromAvailable(stake.amount().value(), availableAccount, clearingAccount));
}

} // namespace

Result<JournalEntrySpec> betPlaced(const CasinoBetPlaced& request) noexcept
{
  const CasinoRound round = CasinoBetPlacedValidator::toCasinoRound(request);
  const bool partial      = request.partial().value_or(false);
  if (const std::optional<RefId>& bonusId = round.bonus_id())
  {
    return bonusBet(round, request.stake(), partial, *bonusId);
  }
  return plainBet(round, request.stake(), partial);
}

} // namespace ledger::templates::casino
