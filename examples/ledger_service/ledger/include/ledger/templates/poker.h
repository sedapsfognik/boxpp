#pragma once

// Poker cash games (proposal §4.3) with pairwise hand settlement (Appendix F). The engine knows
// nothing about tables or hands: a table is a `game_session` ref, a hand is a `game_round` link,
// a pot index is a transfer's group ref.

#include "ledger/templates/common.h"

#include <map>
#include <vector>

namespace ledger::templates::poker
{

JournalEntrySpec waitlistReserved(const Meta& meta, OwnerId player, const std::string& entryId, const Funds& funds, std::string idempotencyKey) noexcept;
// Returns the whole entry to available and closes it.
JournalEntrySpec waitlistReturned(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, std::string idempotencyKey) noexcept;
JournalEntrySpec boughtIn(const Meta& meta, OwnerId player, const std::string& tableId, const Funds& funds, std::string idempotencyKey) noexcept;
// Seats a waitlisted player: the whole entry → player_in_play(table); closes the entry.
JournalEntrySpec
boughtIn(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, const std::string& tableId, std::string idempotencyKey) noexcept;

// Seats a waitlisted player with `funds` chips (the table-rejoin rule may make it differ from what
// the entry holds): the entry pays it, what the entry holds above it goes back to available, what it
// lacks comes from available. Closes the entry.
struct SeatArgs
{
  OwnerId player = 0;
  Funds funds;
  std::string entryId;
  std::string tableId;
  std::string idempotencyKey;
};

JournalEntrySpec boughtIn(const Meta& meta, const SeatArgs& a) noexcept;
// Leaves the table: all chips back to available; closes player_in_play(table).
JournalEntrySpec cashedOut(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, std::string idempotencyKey) noexcept;
// Takes `funds` chips off the table to available; closes player_in_play(table) when that empties it.
JournalEntrySpec cashedOut(const Meta& meta, OwnerId player, const std::string& tableId, const Funds& funds, std::string idempotencyKey) noexcept;
// API restart after a game-server crash: returns hanging money (table or waitlist entry) to available.
Result<JournalEntrySpec> restored(const Meta& meta, const AccountKey& hanging, const std::string& restoreRunId) noexcept;
// Rakeback to available, or to the player's chips at a table (`tableId`).
JournalEntrySpec rakebackPaid(
  const Meta& meta, OwnerId player, const Funds& funds, std::string idempotencyKey, const std::optional<std::string>& tableId = std::nullopt) noexcept;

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
  Amount rake                                = 0;
  std::vector<PotContribution> contributions = {}; // clockwise from the button: decides odd chips
  std::vector<PotWinner> winners             = {}; // clockwise from the button: decides odd chips
};

struct HandSettlementArgs
{
  std::string tableId;
  std::string handId;
  Unit unit;
  std::vector<Pot> pots                 = {}; // main pot first
  std::map<OwnerId, Amount> reportedNet = {}; // the game server's per-player result; must match
  Amount reportedRake                   = 0;
  std::uint32_t rakeShards              = 16;
};

struct HandAllocation
{
  struct Edge
  {
    OwnerId fromPlayer              = 0;
    std::optional<OwnerId> toPlayer = std::nullopt; // nullopt = house rake
    Amount amount                   = 0;
    std::size_t pot                 = 0;
  };

  std::vector<Edge> edges       = {};
  std::map<OwnerId, Amount> net = {};
  Amount rake                   = 0;
};

// Allocation rule v1 (Appendix F §F.2), pot by pot:
//  1. rake from contributors pro rata to their contribution;
//  2. each contributor's remaining chips to the winners pro rata to their share; a winner's
//     transfer to themself is dropped;
//  3. rounding: largest remainder; ties go to the earlier entry in the clockwise order.
// Returns an error for inconsistent input.
Result<HandAllocation> allocateHand(const HandSettlementArgs& args) noexcept;

// One journal entry per hand. Rejected (error) if the allocation doesn't reproduce the reported
// per-player results and rake exactly.
Result<JournalEntrySpec> handSettled(const Meta& meta, const HandSettlementArgs& args) noexcept;

// --- Hand settlement from per-player results ----------------------------------------------------
// What the game server sends today: one signed result per player (after rake), the hand's rake and
// each player's participation rake. No pots, so who won from whom is not known: losers pay winners
// in the order given, then the rake, each loser until paid out (exact, integer).
//
// The rake is money (whole minor units, as the pots were raked). Participation rake is not: it is
// each player's share of that rake, fractional, and the base of rakeback, deposit and referral
// bonuses. It is booked exactly in the RAKE_POINTS unit (kRakePointsPerMinor points per minor
// unit): the hand issues rake x kRakePointsPerMinor points, split by the players' weights with
// largest remainder, so no fraction is lost or invented. Bonuses round once, when they pay.

struct NetResult
{
  OwnerId player = 0;
  Funds net      = {}; // the player's result for the hand, after rake (negative: lost), in the rake's unit
  // The player's participation rake as a weight, in points: llround(rakeDouble x
  // kRakePointsPerMinor). Only the proportions matter: the hand's points always sum to rake x
  // kRakePointsPerMinor.
  Amount participation = 0;
  bool leftTable       = false; // finalization: the player is gone; player_in_play(table) closes if this empties it
};

struct NetSettlementArgs
{
  std::string tableId;
  std::string handId;
  Funds rake; // the hand's rake, whole minor units, in the table's unit: the nets sum to -rake
  std::vector<NetResult> players = {};
  std::uint32_t rakeShards       = 16;
};

// The points each player gets for a hand: rake x kRakePointsPerMinor split by `participation`,
// largest remainder, ties to the earlier player. Empty if rake is 0.
std::vector<Amount> rakePoints(Amount rake, const std::vector<NetResult>& players) noexcept;

// One journal entry per hand (idempotency key "hand:{table}:{hand}", like settleHand): the losers'
// chips to the winners and the rake to house_rake (RAKE unit = the table's), and the rake points
// from house_rake_points_issuer to each player. Rejected (error) if a player is listed twice, the rake or
// a participation is negative, a net isn't in the rake's unit, the results don't sum to -rake, or
// there is rake but no participation.
Result<JournalEntrySpec> handNetsSettled(const Meta& meta, const NetSettlementArgs& args) noexcept;

} // namespace ledger::templates::poker
