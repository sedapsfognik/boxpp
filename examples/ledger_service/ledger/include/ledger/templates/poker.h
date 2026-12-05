#pragma once

// Poker cash games (proposal §4.3) with pairwise hand settlement (Appendix F). The engine knows
// nothing about tables or hands: a table is a `game_session` ref, a hand is a `game_round` link,
// a pot index is a transfer's group ref.

#include "ledger/templates/common.h"

#include <map>
#include <vector>

namespace ledger::templates::poker
{

JournalEntrySpec waitlistReserve(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, Amount amount, std::string idempotencyKey);
// Returns the whole entry to available and closes it.
JournalEntrySpec waitlistReturn(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, std::string idempotencyKey);
JournalEntrySpec buyIn(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, Amount amount, std::string idempotencyKey);
// Seats a waitlisted player: the whole entry → player_in_play(table); closes the entry.
JournalEntrySpec
buyInFromWaitlist(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, const std::string& tableId, std::string idempotencyKey);
// Seats a waitlisted player with `amount` chips (the table-rejoin rule may make it differ from what
// the entry holds): the entry pays it, what the entry holds above it goes back to available, what it
// lacks comes from available. Closes the entry.
struct SeatArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string entryId;
  std::string tableId;
  Amount amount = 0;
  std::string idempotencyKey;
};
JournalEntrySpec seatFromWaitlist(const Meta& meta, const SeatArgs& a);
// Leaves the table: all chips back to available; closes player_in_play(table).
JournalEntrySpec cashout(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, std::string idempotencyKey);
// Takes `amount` chips off the table to available; closes player_in_play(table) when that empties it.
JournalEntrySpec
cashoutAmount(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, Amount amount, std::string idempotencyKey);
// API restart after a game-server crash: returns hanging money (table or waitlist entry) to available.
JournalEntrySpec maintenanceRestore(const Meta& meta, const AccountKey& hanging, const std::string& restoreRunId);
// Rakeback to available, or to the player's chips at a table (`tableId`).
JournalEntrySpec rakeback(const Meta& meta,
                          OwnerId player,
                          Unit unit,
                          Amount amount,
                          std::string idempotencyKey,
                          const std::optional<std::string>& tableId = std::nullopt);

// --- Hand settlement --------------------------------------------------------------------------

struct PotContribution
{
  OwnerId player = 0;
  Amount amount  = 0; // chips in this pot (uncalled bets excluded)
};
struct PotWinner
{
  OwnerId player      = 0;
  std::uint32_t share = 1; // relative share of the pot (1 winner: 1; split pot: 1 and 1)
};
struct Pot
{
  Amount rake = 0;
  std::vector<PotContribution> contributions; // clockwise from the button: decides odd chips
  std::vector<PotWinner> winners;             // clockwise from the button: decides odd chips
};

struct HandSettlementArgs
{
  std::string tableId;
  std::string handId;
  Unit unit;
  std::vector<Pot> pots;                 // main pot first
  std::map<OwnerId, Amount> reportedNet; // the game server's per-player result; must match
  Amount reportedRake      = 0;
  std::uint32_t rakeShards = 16;
};

struct HandAllocation
{
  struct Edge
  {
    OwnerId fromPlayer = 0;
    std::optional<OwnerId> toPlayer; // nullopt = house rake
    Amount amount   = 0;
    std::size_t pot = 0;
  };
  std::vector<Edge> edges;
  std::map<OwnerId, Amount> net;
  Amount rake = 0;
};

// Allocation rule v1 (Appendix F §F.2), pot by pot:
//  1. rake from contributors pro rata to their contribution;
//  2. each contributor's remaining chips to the winners pro rata to their share; a winner's
//     transfer to themself is dropped;
//  3. rounding: largest remainder; ties go to the earlier entry in the clockwise order.
// Returns an error for inconsistent input.
Result<HandAllocation> allocateHand(const HandSettlementArgs& args);

// One journal entry per hand. Rejected (error) if the allocation doesn't reproduce the reported
// per-player results and rake exactly.
Result<JournalEntrySpec> settleHand(const Meta& meta, const HandSettlementArgs& args);

// --- Hand settlement from per-player results ----------------------------------------------------
// What the game server sends today: one signed result per player (after rake) and the rake that
// player paid. No pots, so who won from whom is not known: losers pay winners in the order given,
// each loser until paid out, each winner until paid in (exact, integer).

struct NetResult
{
  OwnerId player = 0;
  Amount net     = 0;     // the player's result for the hand, after rake (negative: lost)
  Amount rake    = 0;     // rake the player paid (>= 0), in minor units (the caller rounds)
  bool leftTable = false; // finalization: the player is gone; player_in_play(table) closes if this empties it
};

struct NetSettlementArgs
{
  std::string tableId;
  std::string handId;
  Unit unit;
  std::vector<NetResult> players;
  std::uint32_t rakeShards = 16;
};

// One journal entry per hand (idempotency key "hand:{table}:{hand}", like settleHand): the losers'
// chips to the winners, then every rake to house_rake. Rejected (error) if a player is listed twice, a
// rake is negative, or the results and rake don't sum to zero.
Result<JournalEntrySpec> settleHandFromNets(const Meta& meta, const NetSettlementArgs& args);

} // namespace ledger::templates::poker
