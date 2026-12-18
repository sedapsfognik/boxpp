#include "HandAllocationValidator.hpp"
#include "HandEdgeValidator.hpp"
#include "PlayerNetValidator.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/chart/RakePoints.hpp"
#include "logic/operations/poker/AllocateHand.hpp"
#include "logic/operations/poker/PokerOperations.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::operations::poker
{

namespace
{

// What the allocation gives each player, by player id.
std::map<PlayerId, Cents> getNetsByPlayer(const std::vector<PlayerNet>& nets) noexcept
{
  std::map<PlayerId, Cents> byPlayer;
  for (const PlayerNet& playerNet : nets)
  {
    byPlayer.emplace(playerNet.playerId(), playerNet.net());
  }

  return byPlayer;
}

// Whether the allocation reproduces what the game server reported: the rake, and every player's net
// (each player reported once). The error, or nullopt.
std::optional<std::string> checkReported(const HandSettlement& hand, const HandAllocation& allocated) noexcept
{
  if (allocated.rake() != hand.reportedRake())
  {
    return "rake mismatch: allocated " + allocated.rake().toString() + ", reported " + hand.reportedRake().toString();
  }

  std::map<PlayerId, Cents> reportedNets;
  for (const PlayerNet& playerNet : hand.reportedNets())
  {
    if (!reportedNets.emplace(playerNet.playerId(), playerNet.net()).second)
    {
      return "player " + playerNet.playerId().toString() + " reported twice";
    }
  }

  const std::map<PlayerId, Cents> netsByPlayer = getNetsByPlayer(allocated.nets());
  std::set<PlayerId> players;
  for (const auto& [player, net] : netsByPlayer)
  {
    players.insert(player);
  }

  for (const auto& [player, net] : reportedNets)
  {
    players.insert(player);
  }

  for (const PlayerId& player : players)
  {
    const auto mine    = netsByPlayer.find(player);
    const auto sent    = reportedNets.find(player);
    const Cents ours   = mine != netsByPlayer.end() ? mine->second : asCents(0);
    const Cents theirs = sent != reportedNets.end() ? sent->second : asCents(0);
    if (ours != theirs)
    {
      return "net mismatch for player " + player.toString() + ": allocated " + ours.toString() + ", reported " + theirs.toString();
    }
  }

  return std::nullopt;
}

// The hand's transfers: every edge of the allocation on the table (the rake to the hand's
// house_rake), then the rake points from house_rake_points_issuer to each player who paid rake.
Result<std::vector<TransferLine>>
getHandTransfers(const HandSettlement& hand, const HandAllocation& allocated, const MoneyConfig& rakePointsMoneyConfig) noexcept
{
  const MoneyConfig& moneyConfig             = hand.moneyConfig();
  const Account houseRakeAccount             = getHouseRakeAccount(moneyConfig, hand.handId());
  const Account houseRakePointsIssuerAccount = getHouseRakePointsIssuerAccount(rakePointsMoneyConfig, hand.handId());
  std::vector<TransferLine> transfers;
  std::map<PlayerId, Cents> raked; // who paid how much rake: exact here, so points = rake x 10^6
  for (const HandEdge& edge : allocated.edges())
  {
    // The pot's index is the transfer's group: a u32 is at most 10 digits, always a GroupRef.
    const GroupRef pot                        = expectValid(GroupRef::create(std::to_string(edge.pot())), "a pot's group");
    const std::optional<PlayerId>& toPlayerId = edge.toPlayerId();
    const Account playerInPlayAccount         = getPlayerInPlayAccount(edge.fromPlayerId(), moneyConfig, hand.tableId());
    const Account toAccount                   = toPlayerId ? getPlayerInPlayAccount(*toPlayerId, moneyConfig, hand.tableId()) : houseRakeAccount;
    transfers.push_back(transfer(playerInPlayAccount, toAccount, edge.amount(), pot));
    if (!toPlayerId)
    {
      Cents& sum                      = raked.try_emplace(edge.fromPlayerId(), asCents(0)).first->second;
      const std::optional<Cents> paid = checked::add(sum, asCents(edge.amount()));
      if (!paid)
      {
        return Result<std::vector<TransferLine>>::fail("a player's rake overflows");
      }

      sum = *paid;
    }
  }

  for (const auto& [player, amount] : raked)
  {
    const std::optional<Cents> points = checked::mul(amount, chart::kRakePointsPerMinor);
    if (!points)
    {
      return Result<std::vector<TransferLine>>::fail("the rake of player " + player.toString() + " is too large to count in points");
    }

    const Result<TransferLine> line = transfer(houseRakePointsIssuerAccount, getPlayerRakePointsAccount(player, rakePointsMoneyConfig), *points);
    if (!line.value)
    {
      return Result<std::vector<TransferLine>>::fail(line.error);
    }

    transfers.push_back(*line.value);
  }

  return Result<std::vector<TransferLine>>::of(transfers);
}

} // namespace

Result<JournalEntrySpec> handSettled(const HandSettlement& hand) noexcept
{
  const Result<HandAllocation> allocation = allocateHand(hand);
  if (!allocation.value)
  {
    return Result<JournalEntrySpec>::fail(allocation.error);
  }

  const HandAllocation& allocated = *allocation.value;
  if (const std::optional<std::string> mismatch = checkReported(hand, allocated))
  {
    return Result<JournalEntrySpec>::fail(*mismatch);
  }

  if (allocated.edges().empty())
  {
    return Result<JournalEntrySpec>::fail("hand moves no money");
  }

  const MoneyConfig& moneyConfig                         = hand.moneyConfig();
  const std::optional<MoneyConfig> rakePointsMoneyConfig = chart::getRakePointsMoneyConfig(moneyConfig);
  if (!rakePointsMoneyConfig)
  {
    return Result<JournalEntrySpec>::fail("money type " + ledger_api::toStringStd(moneyConfig.moneyTypeId()) + " is never raked");
  }

  const Result<std::vector<TransferLine>> handTransfers = getHandTransfers(hand, allocated, *rakePointsMoneyConfig);
  if (!handTransfers.value)
  {
    return Result<JournalEntrySpec>::fail(handTransfers.error);
  }

  const Result<IdempotencyKey> idempotencyKey = asResult(IdempotencyKey::create("hand:" + hand.tableId().value() + ":" + hand.handId().value()));
  if (!idempotencyKey.value)
  {
    return Result<JournalEntrySpec>::fail(idempotencyKey.error);
  }

  return getJournalEntrySpec({
    .operationId      = LedgerOperation::PokerHandSettled,
    .operationVersion = chart::version1(),
    .reasonId         = hand.reasonId(),
    .idempotencyKey   = *idempotencyKey.value,
    .links            = {getGameSessionLink(hand.tableId()), getGameRoundLink(hand.handId())},
    .transfers        = *handTransfers.value,
  });
}

} // namespace ledger::operations::poker
