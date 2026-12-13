#pragma once

// Poker cash games (proposal §4.3) with pairwise hand settlement (Appendix F). The engine knows
// nothing about tables or hands: a table is a `game_session` ref, a hand is a `game_round` link,
// a pot index is a transfer's group ref.
// Each template is in ledger/src/templates/poker/<JournalTemplate>.cpp (PokerBoughtIn.cpp, …).

#include "HandAllocation.hpp"
#include "HandPlayer.hpp"
#include "HandSettlement.hpp"
#include "PokerBoughtIn.hpp"
#include "PokerCashedOut.hpp"
#include "PokerHandNetsSettled.hpp"
#include "PokerRakebackPaid.hpp"
#include "PokerRestored.hpp"
#include "PokerWaitlistReserved.hpp"
#include "PokerWaitlistReturned.hpp"
#include "generated/cpp/types/RefId.hpp"
#include "ledger/templates/Common.hpp"

#include <vector>

namespace ledger::templates::poker
{

using ledger_api::RefId;

// A buy-in reserved while the player waits for a seat: available → player_in_waitlist(entry).
Result<JournalEntrySpec> waitlistReserved(const PokerWaitlistReserved& request) noexcept;
// Returns the whole entry to available and closes it.
Result<JournalEntrySpec> waitlistReturned(const PokerWaitlistReturned& request) noexcept;
// Chips onto a table: from available → player_in_play(table). With `waitlist_entry_id` it seats a
// waitlisted player with `funds` chips (the table-rejoin rule may make it differ from what the entry
// holds): the entry pays it, what the entry holds above it goes back to available, what it lacks
// comes from available. Closes the entry.
Result<JournalEntrySpec> boughtIn(const PokerBoughtIn& request) noexcept;
// Seats a waitlisted player (reason BuyIn): the whole entry → player_in_play(table); closes the
// entry. No endpoint posts it (the buy-in endpoint seats with `funds`): tests and scenarios do.
Result<JournalEntrySpec> boughtIn(
  const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& waitlistEntryId, const RefId& tableId, const IdempotencyKey& idempotencyKey) noexcept;
// Leaves the table: all chips back to available; closes player_in_play(table). With `funds` it takes
// that many chips off the table to available and closes player_in_play(table) when that empties it;
// `funds` in another money config than `money_config` is refused.
Result<JournalEntrySpec> cashedOut(const PokerCashedOut& request) noexcept;
// API restart after a game-server crash: returns hanging money (table or waitlist entry) to available.
Result<JournalEntrySpec> restored(const PokerRestored& request) noexcept;
// Rakeback to available, or to the player's chips at a table (`table_id`).
Result<JournalEntrySpec> rakebackPaid(const PokerRakebackPaid& request) noexcept;

// --- Hand settlement --------------------------------------------------------------------------

// Allocation rule v1 (Appendix F §F.2), pot by pot:
//  1. rake from contributors pro rata to their contribution;
//  2. each contributor's remaining chips to the winners pro rata to their share; a winner's
//     transfer to themself is dropped;
//  3. rounding: largest remainder; ties go to the earlier entry in the clockwise order.
// The allocation's nets are every player an edge moves, by player id. Returns an error for
// inconsistent input.
Result<HandAllocation> allocateHand(const HandSettlement& hand) noexcept;

// One journal entry per hand. Rejected (error) if the allocation doesn't reproduce the reported
// per-player results (a player reported twice too) and rake exactly.
Result<JournalEntrySpec> handSettled(const HandSettlement& hand) noexcept;

// --- Hand settlement from per-player results ----------------------------------------------------
// What the game server sends today: one signed result per player (after rake), the hand's rake and
// each player's participation rake. No pots, so who won from whom is not known: losers pay winners
// in the order given, then the rake, each loser until paid out (exact, integer).
//
// The rake is money (whole minor units, as the pots were raked). Participation rake is not: it is
// each player's share of that rake, fractional, and the base of rakeback, deposit and referral
// bonuses. It is booked exactly in the rake points money config (kRakePointsPerMinor points per
// minor unit): the hand issues rake x kRakePointsPerMinor points, split by the players' weights with
// largest remainder, so no fraction is lost or invented. Bonuses round once, when they pay.

// The points each player gets for a hand: rake x kRakePointsPerMinor split by `participation`,
// largest remainder, ties to the earlier player. All 0 if rake is 0.
std::vector<Amount> rakePoints(Amount rake, const std::vector<HandPlayer>& players) noexcept;

// One journal entry per hand (idempotency key "hand:{table}:{hand}", like handSettled): the losers'
// chips to the winners and the rake to house_rake (in the table's money config), and the rake points
// from house_rake_points_issuer to each player. Rejected (error) if a player is listed twice, a net
// isn't in the rake's money config, the results don't sum to -rake, or there is rake but no participation.
Result<JournalEntrySpec> handNetsSettled(const PokerHandNetsSettled& request) noexcept;

} // namespace ledger::templates::poker
