#pragma once

// Poker cash games (proposal §4.3) with pairwise hand settlement (Appendix F). The engine knows
// nothing about tables or hands: a table is a `game_session` ref, a hand is a `game_round` link,
// a pot index is a transfer's group ref.
// Each operation is in src/service/<LedgerOperation>.cpp (LedgerService::planPokerBoughtIn, …).

#include "HandSettlement.hpp"
#include "MoneyConfig.hpp"
#include "PokerBoughtIn.hpp"
#include "PokerCashedOut.hpp"
#include "PokerHandNetsSettled.hpp"
#include "PokerRakebackPaid.hpp"
#include "PokerRestored.hpp"
#include "PokerWaitlistReserved.hpp"
#include "PokerWaitlistReturned.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"

#include <vector>

namespace ledger::operations::poker
{

// Seats a waitlisted player (reason BuyIn): the whole entry → player_in_play(table); closes the
// entry. No endpoint posts it (the buy-in endpoint seats with `funds`): tests and scenarios do.
Result<JournalEntrySpec> boughtIn(const PlayerId& playerId,
                                  const MoneyConfig& moneyConfig,
                                  const ExternalRefId& waitlistEntryId,
                                  const ExternalRefId& tableId,
                                  const IdempotencyKey& getIdempotencyKey) noexcept;

// --- Hand settlement --------------------------------------------------------------------------

// One journal entry per hand, as allocateHand() (poker/AllocateHand.hpp) allocates it. Rejected (error) if the allocation doesn't reproduce the reported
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
// largest remainder, so no fraction is lost or invented (splitRakePoints(), poker/SplitRakePoints.hpp).
// Bonuses round once, when they pay.

} // namespace ledger::operations::poker
