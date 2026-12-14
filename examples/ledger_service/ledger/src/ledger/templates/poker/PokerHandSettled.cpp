#include "HandAllocationValidator.hpp"
#include "HandEdgeValidator.hpp"
#include "PlayerNetValidator.hpp"
#include "ledger/core/AsCents.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/Shards.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/RakePoints.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/poker/AllocateHand.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::templates::poker
{

namespace
{

// What the allocation gives each player, by player id.
std::map<PlayerId, Cents> netsByPlayer(const std::vector<PlayerNet>& nets) noexcept
{
  std::map<PlayerId, Cents> byPlayer;
  for (const PlayerNet& playerNet : nets)
  {
    byPlayer.emplace(playerNet.player_id(), playerNet.net());
  }
  return byPlayer;
}

// Whether the allocation reproduces what the game server reported: the rake, and every player's net
// (each player reported once). The error, or nullopt.
std::optional<std::string> checkReported(const HandSettlement& hand, const HandAllocation& allocated) noexcept
{
  if (allocated.rake() != hand.reported_rake())
  {
    return "rake mismatch: allocated " + std::to_string(allocated.rake().value()) + ", reported " + std::to_string(hand.reported_rake().value());
  }
  std::map<PlayerId, Cents> reportedNets;
  for (const PlayerNet& playerNet : hand.reported_nets())
  {
    if (!reportedNets.emplace(playerNet.player_id(), playerNet.net()).second)
    {
      return "player " + std::to_string(playerNet.player_id().value()) + " reported twice";
    }
  }
  const std::map<PlayerId, Cents> allocatedNets = netsByPlayer(allocated.nets());
  std::set<PlayerId> players;
  for (const auto& [player, net] : allocatedNets)
  {
    players.insert(player);
  }
  for (const auto& [player, net] : reportedNets)
  {
    players.insert(player);
  }
  for (const PlayerId& player : players)
  {
    const auto mine    = allocatedNets.find(player);
    const auto sent    = reportedNets.find(player);
    const Cents ours   = mine != allocatedNets.end() ? mine->second : asCents(0);
    const Cents theirs = sent != reportedNets.end() ? sent->second : asCents(0);
    if (ours != theirs)
    {
      return "net mismatch for player " + std::to_string(player.value()) + ": allocated " + std::to_string(ours.value()) + ", reported " +
             std::to_string(theirs.value());
    }
  }
  return std::nullopt;
}

// The hand's transfers: every edge of the allocation on the table (the rake to house_rake on
// `shard`), then the rake points from house_rake_points_issuer to each player who paid rake.
Result<std::vector<TransferLine>>
handTransfers(const HandSettlement& hand, const HandAllocation& allocated, const MoneyConfig& rakePointsMoneyConfig, const std::uint32_t shard) noexcept
{
  const MoneyConfig& moneyConfig        = hand.money_config();
  const Account rakeAccount             = houseRakeAccount(moneyConfig, shard);
  const Account rakePointsIssuerAccount = houseRakePointsIssuerAccount(rakePointsMoneyConfig, shard);
  std::vector<TransferLine> transfers;
  std::map<PlayerId, Cents> raked; // who paid how much rake: exact here, so points = rake x 10^6
  for (const HandEdge& edge : allocated.edges())
  {
    // The pot's index is the transfer's group: a u32 is at most 10 digits, always a GroupRef.
    const GroupRef pot                    = expectValid(GroupRef::create(std::to_string(edge.pot())), "a pot's group");
    const std::optional<PlayerId>& winner = edge.to_player_id();
    const Account fromAccount             = playerInPlayAccount(edge.from_player_id(), moneyConfig, hand.table_id());
    const Account toAccount               = winner ? playerInPlayAccount(*winner, moneyConfig, hand.table_id()) : rakeAccount;
    transfers.push_back(transfer(fromAccount, toAccount, edge.amount(), pot));
    if (!winner)
    {
      Cents& sum                      = raked.try_emplace(edge.from_player_id(), asCents(0)).first->second;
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
      return Result<std::vector<TransferLine>>::fail("the rake of player " + std::to_string(player.value()) + " is too large to count in points");
    }
    const Result<TransferLine> line = transfer(rakePointsIssuerAccount, playerRakePointsAccount(player, rakePointsMoneyConfig), *points);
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
  const MoneyConfig& moneyConfig                         = hand.money_config();
  const std::optional<MoneyConfig> rakePointsMoneyConfig = chart::rakePointsMoneyConfig(moneyConfig);
  if (!rakePointsMoneyConfig)
  {
    return Result<JournalEntrySpec>::fail("money type " + ledger_api::toStringStd(moneyConfig.money_type_id()) + " is never raked");
  }
  const Result<std::vector<TransferLine>> transfers = handTransfers(hand, allocated, *rakePointsMoneyConfig, shardOf(hand.hand_id(), hand.rake_shards()));
  if (!transfers.value)
  {
    return Result<JournalEntrySpec>::fail(transfers.error);
  }
  const Result<IdempotencyKey> idempotencyKey = asResult(IdempotencyKey::create("hand:" + hand.table_id().value() + ":" + hand.hand_id().value()));
  if (!idempotencyKey.value)
  {
    return Result<JournalEntrySpec>::fail(idempotencyKey.error);
  }
  return journalEntrySpec({
    .template_id      = JournalTemplate::PokerHandSettled,
    .template_version = chart::version1(),
    .reason_id        = hand.reason_id(),
    .idempotency_key  = *idempotencyKey.value,
    .links            = {gameSessionLink(hand.table_id()), gameRoundLink(hand.hand_id())},
    .transfers        = *transfers.value,
  });
}

} // namespace ledger::templates::poker
