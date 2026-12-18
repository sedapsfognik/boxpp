#include "HandPlayer.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/chart/RakePoints.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "logic/operations/poker/SplitRakePoints.hpp"
#include "service/LedgerService.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

Receipt LedgerService::pokerHandNetsSettled(const PokerHandNetsSettled& request) noexcept
{
  return getReceiptOfPosting(planPokerHandNetsSettled(request));
}

namespace ledger::operations::poker
{

namespace
{

// The rules of the request no type states: each player once, every net in the rake's money config,
// sums that fit a Cents, results that balance the rake, participation where there is rake. The
// error, or nullopt.
std::optional<std::string> checkHand(const PokerHandNetsSettled& request, const MoneyConfig& moneyConfig) noexcept
{
  const Cents rakeAmount = asCents(request.rake().amount());
  std::set<PlayerId> seen;
  Cents sum            = asCents(0);
  std::int64_t weights = 0;
  for (const HandPlayer& handPlayer : request.players())
  {
    const std::string player = handPlayer.player_id().toString();
    if (!seen.insert(handPlayer.player_id()).second)
    {
      return "player " + player + " listed twice";
    }

    if (getMoneyConfig(handPlayer.net()) != moneyConfig)
    {
      return "the net of player " + player + " isn't in the rake's money type and currency";
    }

    const std::optional<Cents> nextSum            = checked::add(sum, handPlayer.net().amount());
    const std::optional<std::int64_t> nextWeights = checked::add(weights, handPlayer.participation().value());
    if (!nextSum || !nextWeights || !checked::neg(handPlayer.net().amount()))
    {
      return "the results or participations of the hand overflow";
    }

    sum     = *nextSum;
    weights = *nextWeights;
  }

  if (rakeAmount > std::numeric_limits<std::int64_t>::max() / chart::kRakePointsPerMinor)
  {
    return "the rake is too large to count in points";
  }

  const std::optional<Cents> total = checked::add(sum, rakeAmount);
  if (!total || *total != 0)
  {
    return "results don't balance the rake: they sum to " + sum.toString() + ", rake is " + rakeAmount.toString();
  }

  if (rakeAmount > 0 && weights == 0)
  {
    return "the hand has rake but no participation";
  }

  return std::nullopt;
}

// Losers pay the winners, then the rake: the rake is the last "winner", so no table account dips
// below zero inside the journal entry and the house takes exactly what the pots were raked.
Result<std::vector<TransferLine>> losersPayWinners(const PokerHandNetsSettled& request, const MoneyConfig& moneyConfig, const Account& rakeAccount) noexcept
{
  const ExternalRefId& tableId = request.table_id();
  const Cents rakeAmount       = asCents(request.rake().amount());
  std::vector<std::pair<PlayerId, Cents>> losers;
  std::vector<std::pair<std::optional<PlayerId>, Cents>> winners;
  for (const HandPlayer& handPlayer : request.players())
  {
    const Cents net = handPlayer.net().amount();
    if (net < 0)
    {
      losers.emplace_back(handPlayer.player_id(), asCents(-net));
    }
    else if (net > 0)
    {
      winners.emplace_back(handPlayer.player_id(), net);
    }
  }

  if (rakeAmount > 0)
  {
    winners.emplace_back(std::nullopt, rakeAmount);
  }

  std::vector<TransferLine> transfers;
  std::uint64_t winnerIndex = 0;
  for (auto& [loser, owes] : losers)
  {
    while (owes > 0)
    {
      std::pair<std::optional<PlayerId>, Cents>* const next = boxpp::elementAt(winners, winnerIndex);
      if (!next)
      {
        return Result<std::vector<TransferLine>>::fail("the losers owe more than the winners and the rake take");
      }

      auto& [winner, due]               = *next;
      const Cents moved                 = std::min(owes, due);
      const Account playerInPlayAccount = getPlayerInPlayAccount(loser, moneyConfig, tableId);
      const Account toAccount           = winner ? getPlayerInPlayAccount(*winner, moneyConfig, tableId) : rakeAccount;
      const Result<TransferLine> line   = transfer(playerInPlayAccount, toAccount, moved);
      if (!line.value)
      {
        return Result<std::vector<TransferLine>>::fail(line.error);
      }

      transfers.push_back(*line.value);
      owes = asCents(owes - moved);
      due  = asCents(due - moved);
      if (due == 0)
      {
        ++winnerIndex;
      }
    }
  }

  return Result<std::vector<TransferLine>>::of(transfers);
}

// Participation rake, exact, in points: from the hand's house_rake_points_issuer to each player
// with a share of the rake.
Result<std::vector<TransferLine>> getRakePointsTransfers(const PokerHandNetsSettled& request, const MoneyConfig& getRakePointsMoneyConfig) noexcept
{
  const std::vector<Cents> points            = splitRakePoints(asCents(request.rake().amount()), request.players());
  const Account houseRakePointsIssuerAccount = getHouseRakePointsIssuerAccount(rakePointsMoneyConfig, request.hand_id());
  std::vector<TransferLine> transfers;
  std::uint64_t playerIndex = 0;
  for (const HandPlayer& handPlayer : request.players())
  {
    const Cents* const mine = boxpp::elementAt(points, playerIndex++);
    if (!mine || *mine <= 0)
    {
      continue;
    }

    const Result<TransferLine> line = transfer(houseRakePointsIssuerAccount, getPlayerRakePointsAccount(handPlayer.player_id(), rakePointsMoneyConfig), *mine);
    if (!line.value)
    {
      return Result<std::vector<TransferLine>>::fail(line.error);
    }

    transfers.push_back(*line.value);
  }

  return Result<std::vector<TransferLine>>::of(transfers);
}

// The table account of each player who left with the hand, and that player's net in it.
std::vector<std::pair<Account, Cents>> getLeavingPlayers(const PokerHandNetsSettled& request, const MoneyConfig& moneyConfig) noexcept
{
  std::vector<std::pair<Account, Cents>> leaving;
  for (const HandPlayer& handPlayer : request.players())
  {
    if (handPlayer.left_table())
    {
      leaving.emplace_back(getPlayerInPlayAccount(handPlayer.player_id(), moneyConfig, request.table_id()), handPlayer.net().amount());
    }
  }

  return leaving;
}

// The planner input of the hand: the ids of the players who left, each followed by ';'.
std::string getLeavingPlannerInput(const PokerHandNetsSettled& request) noexcept
{
  std::string plannerInput;
  for (const HandPlayer& handPlayer : request.players())
  {
    if (handPlayer.left_table())
    {
      plannerInput += handPlayer.player_id().toString() + ";";
    }
  }

  return plannerInput;
}

// Finalization: a player who left closes their table account when the hand empties it. None when
// nobody left.
Planner closeLeavers(const std::vector<std::pair<Account, Cents>>& leaving) noexcept
{
  if (leaving.empty())
  {
    return Planner{};
  }

  return [leaving](const BalanceView& balances) noexcept
  {
    std::vector<Account> close;
    for (const auto& [inPlayAccount, net] : leaving)
    {
      if (balances.getStatus(inPlayAccount) == AccountStatus::Open && checked::add(balances.getBalance(inPlayAccount), net) == std::optional<Cents>(asCents(0)))
      {
        close.push_back(inPlayAccount);
      }
    }

    return planned({}, std::move(close));
  };
}

} // namespace

} // namespace ledger::operations::poker

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerHandNetsSettled(const PokerHandNetsSettled& request) noexcept
{
  if (request.players().empty())
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("hand has no players");
  }

  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.rake());
  if (const std::optional<std::string> error = ledger::operations::poker::checkHand(request, moneyConfig))
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(*error);
  }

  const std::optional<MoneyConfig> rakePointsMoneyConfig = ledger::chart::getRakePointsMoneyConfig(moneyConfig);
  if (request.rake().amount().value() > 0 && !rakePointsMoneyConfig)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("money type " + ledger_api::toStringStd(moneyConfig.money_type_id()) + " is never raked");
  }

  const ledger::Result<std::vector<TransferLine>> payouts =
    ledger::operations::poker::losersPayWinners(request, moneyConfig, ledger::operations::getHouseRakeAccount(moneyConfig, request.hand_id()));

  if (!payouts.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(payouts.error);
  }

  std::vector<TransferLine> transfers = *payouts.value;
  if (rakePointsMoneyConfig)
  {
    const ledger::Result<std::vector<TransferLine>> points = ledger::operations::poker::getRakePointsTransfers(request, *rakePointsMoneyConfig);
    if (!points.value)
    {
      return ledger::Result<ledger::JournalEntrySpec>::fail(points.error);
    }

    transfers.insert(transfers.end(), points.value->begin(), points.value->end());
  }

  if (transfers.empty())
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("hand moves no money");
  }

  const std::vector<std::pair<Account, ledger::Cents>> leaving = ledger::operations::poker::getLeavingPlayers(request, moneyConfig);
  std::vector<Account> reads;
  for (const auto& [inPlayAccount, net] : leaving)
  {
    reads.push_back(inPlayAccount);
  }

  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::PokerHandNetsSettled,
      .operation_version = ledger::chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {ledger::operations::getGameSessionLink(request.table_id()), ledger::operations::getGameRoundLink(request.hand_id())},
      .transfers         = std::move(transfers),
      .reads             = std::move(reads),
      .planner_input     = ledger::operations::poker::getLeavingPlannerInput(request),
    },
    ledger::operations::poker::closeLeavers(leaving));
}
