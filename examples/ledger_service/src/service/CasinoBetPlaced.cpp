#include "CasinoBetPlacedValidator.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/casino/CasinoRounds.hpp"
#include "logic/operations/casino/CasinoWallets.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "service/LedgerService.hpp"

#include <algorithm>
#include <optional>
#include <string>

Receipt LedgerService::casinoBetPlaced(const CasinoBetPlaced& request) noexcept
{
  return getReceiptOfPosting(planCasinoBetPlaced(request));
}

namespace ledger::operations::casino
{

namespace
{

// The planner of a stake on a live bonus: its deposit first, then available, then held winnings.
// `partial`: take what the wallet holds, the casino covers the rest.
Planner stakeFromBonusWallet(
  const Cents& stakeAmount, const bool partial, const CasinoWallet& wallet, const Account& availableAccount, const Account& clearingAccount) noexcept
{
  return [stakeAmount, partial, wallet, availableAccount, clearingAccount](const BalanceView& balances) noexcept
  {
    if (getBonusState(balances, wallet) != CasinoBonusState::Active)
    {
      return rejected("the bonus is not active");
    }

    const Cents balance = balances.getBalance(wallet.restricted());
    const Cents free    = std::max(asCents(0), balances.getBalance(availableAccount));
    const Cents held    = balances.getBalance(wallet.winnings());
    // Three balances can add up past int64; the stake can't, so the minimum fits.
    const __int128 spendable = static_cast<__int128>(balance.value()) + free.value() + held.value();
    const Cents wanted       = partial ? asCents(static_cast<std::int64_t>(std::min<__int128>(stakeAmount.value(), spendable))) : stakeAmount;
    if (wanted == 0)
    {
      return rejected("no money for the stake");
    }

    const Cents fromPrincipal = std::min(wanted, balance);
    const Cents fromFree      = std::min(asCents(wanted - fromPrincipal), free);
    const Cents fromHeld      = std::min(asCents(wanted - fromPrincipal - fromFree), held);
    const Cents rest          = asCents(wanted - fromPrincipal - fromFree - fromHeld);
    return moves({transferIfAny(wallet.restricted(), clearingAccount, fromPrincipal),
                  transferIfAny(availableAccount, clearingAccount, asCents(fromFree + rest)), // short: the engine refuses
                  transferIfAny(wallet.winnings(), clearingAccount, fromHeld)});
  };
}

// The planner of a partial stake without a bonus: what available holds, up to the stake.
Planner partialStakeFromAvailable(const Cents& stakeAmount, const Account& availableAccount, const Account& clearingAccount) noexcept
{
  return [stakeAmount, availableAccount, clearingAccount](const BalanceView& balances) noexcept
  {
    const Cents taken = std::min(stakeAmount, std::max(asCents(0), balances.getBalance(availableAccount)));
    return taken == 0 ? rejected("no money for the stake") : moves({transferIfAny(availableAccount, clearingAccount, taken)});
  };
}

// A stake on a live bonus.
Result<JournalEntrySpec> bonusBet(const CasinoRound& round, const Funds& stake, const bool partial, const ExternalRefId& bonusId) noexcept
{
  const Result<IdempotencyKey> roundKey = getRoundKey(round);
  if (!roundKey.value)
  {
    return Result<JournalEntrySpec>::fail(roundKey.error);
  }

  const MoneyConfig moneyConfig                 = getMoneyConfig(stake);
  const CasinoWallet wallet                     = getWallet(round.player_id(), moneyConfig, bonusId);
  const Account playerAvailableAccount          = getPlayerAvailableAccount(round.player_id(), moneyConfig);
  const Account casinoAggregatorClearingAccount = getCasinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig, round.round_id());
  return getJournalEntrySpec(
    {
      .operation_id      = LedgerOperation::CasinoBetPlaced,
      .operation_version = chart::version1(),
      .reason_id         = round.reason_id(),
      .idempotency_key   = *roundKey.value,
      .links             = getRoundLinks(round),
      .reads             = getWalletReads(wallet, {playerAvailableAccount, casinoAggregatorClearingAccount}),
      .planner_input     = stake.amount().toString() + (partial ? ";partial" : ""),
    },
    stakeFromBonusWallet(asCents(stake.amount()), partial, wallet, playerAvailableAccount, casinoAggregatorClearingAccount));
}

// A stake without a bonus: available → the aggregator; `partial`, what available holds.
Result<JournalEntrySpec> plainBet(const CasinoRound& round, const Funds& stake, const bool partial) noexcept
{
  const Result<IdempotencyKey> roundKey = getRoundKey(round);
  if (!roundKey.value)
  {
    return Result<JournalEntrySpec>::fail(roundKey.error);
  }

  const MoneyConfig moneyConfig                 = getMoneyConfig(stake);
  const Account playerAvailableAccount          = getPlayerAvailableAccount(round.player_id(), moneyConfig);
  const Account casinoAggregatorClearingAccount = getCasinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig, round.round_id());
  const std::string plannerInput                = round.player_id().toString() + ";" + round.aggregator_id().value() + ";" + stake.amount().toString();
  if (!partial)
  {
    return getJournalEntrySpec({
      .operation_id      = LedgerOperation::CasinoBetPlaced,
      .operation_version = chart::version1(),
      .reason_id         = round.reason_id(),
      .idempotency_key   = *roundKey.value,
      .links             = getRoundLinks(round),
      .transfers         = {transfer(playerAvailableAccount, casinoAggregatorClearingAccount, stake.amount())},
      .planner_input     = plannerInput,
    });
  }

  return getJournalEntrySpec(
    {
      .operation_id      = LedgerOperation::CasinoBetPlaced,
      .operation_version = chart::version1(),
      .reason_id         = round.reason_id(),
      .idempotency_key   = *roundKey.value,
      .links             = getRoundLinks(round),
      .reads             = {playerAvailableAccount, casinoAggregatorClearingAccount},
      .planner_input     = plannerInput + ";partial",
    },
    partialStakeFromAvailable(asCents(stake.amount()), playerAvailableAccount, casinoAggregatorClearingAccount));
}

} // namespace

} // namespace ledger::operations::casino

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCasinoBetPlaced(const CasinoBetPlaced& request) noexcept
{
  const CasinoRound round = CasinoBetPlacedValidator::toCasinoRound(request);
  const bool partial      = request.partial().value_or(false);
  if (const std::optional<ledger::ExternalRefId>& bonusId = round.bonus_id())
  {
    return ledger::operations::casino::bonusBet(round, request.stake(), partial, *bonusId);
  }

  return ledger::operations::casino::plainBet(round, request.stake(), partial);
}
