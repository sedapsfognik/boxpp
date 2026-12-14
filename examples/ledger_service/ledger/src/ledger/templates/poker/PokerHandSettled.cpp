#include "HandAllocationValidator.hpp"
#include "HandEdgeValidator.hpp"
#include "PlayerNetValidator.hpp"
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
#include <set>
#include <string>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::templates::poker
{

Result<JournalEntrySpec> handSettled(const HandSettlement& hand) noexcept
{
  const auto allocation = allocateHand(hand);
  if (!allocation.value)
  {
    return Result<JournalEntrySpec>::fail(allocation.error);
  }
  const HandAllocation& allocated = *allocation.value;

  if (allocated.rake() != hand.reported_rake())
  {
    return Result<JournalEntrySpec>::fail("rake mismatch: allocated " + std::to_string(allocated.rake().value()) + ", reported " +
                                          std::to_string(hand.reported_rake().value()));
  }
  std::map<PlayerId, Amount> reportedNets;
  for (const auto& playerNet : hand.reported_nets())
  {
    if (!reportedNets.emplace(playerNet.player_id(), playerNet.net().value()).second)
    {
      return Result<JournalEntrySpec>::fail("player " + std::to_string(playerNet.player_id().value()) + " reported twice");
    }
  }
  std::map<PlayerId, Amount> allocatedNets;
  for (const auto& playerNet : allocated.nets())
  {
    allocatedNets.emplace(playerNet.player_id(), playerNet.net().value());
  }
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
    const auto mine     = allocatedNets.find(player);
    const auto sent     = reportedNets.find(player);
    const Amount ours   = mine != allocatedNets.end() ? mine->second : 0;
    const Amount theirs = sent != reportedNets.end() ? sent->second : 0;
    if (ours != theirs)
    {
      return Result<JournalEntrySpec>::fail("net mismatch for player " + std::to_string(player.value()) + ": allocated " + std::to_string(ours) +
                                            ", reported " + std::to_string(theirs));
    }
  }
  if (allocated.edges().empty())
  {
    return Result<JournalEntrySpec>::fail("hand moves no money");
  }
  const MoneyConfig& moneyConfig   = hand.money_config();
  const auto rakePointsMoneyConfig = chart::rakePointsMoneyConfig(moneyConfig);
  if (!rakePointsMoneyConfig)
  {
    return Result<JournalEntrySpec>::fail("money type " + ledger_api::toStringStd(moneyConfig.money_type_id()) + " is never raked");
  }

  const std::uint32_t shard             = shardOf(hand.hand_id(), hand.rake_shards());
  const Account rakeAccount             = houseRakeAccount(moneyConfig, shard);
  const Account rakePointsIssuerAccount = houseRakePointsIssuerAccount(*rakePointsMoneyConfig, shard);
  std::vector<TransferLine> transfers;
  std::map<PlayerId, Amount> raked; // who paid how much rake: exact here, so points = rake x 10^6
  for (const auto& edge : allocated.edges())
  {
    // The pot's index is the transfer's group: allocated u32 is at most 10 digits, always allocated GroupRef.
    const GroupRef pot        = expectValid(GroupRef::create(std::to_string(edge.pot())), "a pot's group");
    const auto& winner        = edge.to_player_id();
    const Account fromAccount = playerInPlayAccount(edge.from_player_id(), moneyConfig, hand.table_id());
    const Account toAccount   = winner ? playerInPlayAccount(*winner, moneyConfig, hand.table_id()) : rakeAccount;
    transfers.push_back(transfer(fromAccount, toAccount, edge.amount(), pot));
    if (!winner)
    {
      Amount& sum     = raked.try_emplace(edge.from_player_id(), 0).first->second;
      const auto paid = checked::add(sum, edge.amount().value());
      if (!paid)
      {
        return Result<JournalEntrySpec>::fail("a player's rake overflows");
      }
      sum = *paid;
    }
  }
  for (const auto& [player, amount] : raked)
  {
    const auto points = checked::mul(amount, chart::kRakePointsPerMinor);
    if (!points)
    {
      return Result<JournalEntrySpec>::fail("the rake of player " + std::to_string(player.value()) + " is too large to count in points");
    }
    const auto line = transfer(rakePointsIssuerAccount, playerRakePointsAccount(player, *rakePointsMoneyConfig), *points);
    if (!line.value)
    {
      return Result<JournalEntrySpec>::fail(line.error);
    }
    transfers.push_back(*line.value);
  }
  const auto idempotencyKey = asResult(IdempotencyKey::create("hand:" + hand.table_id().value() + ":" + hand.hand_id().value()));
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
    .transfers        = std::move(transfers),
  });
}

} // namespace ledger::templates::poker
