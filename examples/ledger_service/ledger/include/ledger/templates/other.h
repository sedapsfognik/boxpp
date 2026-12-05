#pragma once

// Tournaments (§4.4), promotions and transfers (§4.6), operational templates (§4.7).

#include "ledger/templates/common.h"

namespace ledger::templates
{

namespace tournaments
{
// player → tournament_pool(t) : buyIn, player → house_fee_income : fee.
JournalEntrySpec registerPlayer(const Meta& meta, OwnerId player, Unit unit, const std::string& tournamentId, Amount buyIn, Amount fee);
// Unregistration / cancellation: buy-in and fee back to the player.
JournalEntrySpec unregisterPlayer(const Meta& meta, OwnerId player, Unit unit, const std::string& tournamentId, Amount buyIn, Amount fee);
// Guaranteed prize pool top-up by the house.
JournalEntrySpec overlay(const Meta& meta, Unit unit, const std::string& tournamentId, Amount amount);
// Prize to one winner. `lastPrize` closes the pool, which must then be empty (invariant I7).
JournalEntrySpec awardPrize(const Meta& meta, OwnerId player, Unit unit, const std::string& tournamentId, Amount amount, bool lastPrize);

// --- Pool and chips (today's game-server flow, with the money it implies booked) ---------------
// A tournament holds real money in tournament_pool(t) and the house's fee in house_fee_income, and
// issues its chips from tournament_chip_issuer(t) in the chip unit to player_in_play(session): the
// session is the game-session ref the chips sit on (the table id the game server uses).

struct BuyInArgs
{
  OwnerId player = 0;
  Unit unit; // the money paid
  std::string tournamentId;
  std::optional<std::string> entryId; // pays from this waitlist entry (closed; the rest back to available)
  Amount buyIn = 0;                   // → tournament_pool(t)
  Amount fee   = 0;                   // → house_fee_income (the platform calls it rake)
  Unit chipUnit;                      // the chips issued
  std::string session;
  Amount chips = 0; // 0: none issued now
  std::string idempotencyKey;
};
JournalEntrySpec buyIn(const Meta& meta, const BuyInArgs& a);

// Chips issued (signedChips > 0) or burned (< 0) for a player during the tournament.
JournalEntrySpec chips(const Meta& meta,
                       OwnerId player,
                       Unit chipUnit,
                       const std::string& tournamentId,
                       const std::string& session,
                       Amount signedChips,
                       std::string idempotencyKey);
// The player leaves the tournament table: every chip they hold there is burned and the account closed.
JournalEntrySpec
burnChips(const Meta& meta, OwnerId player, Unit chipUnit, const std::string& tournamentId, const std::string& session, std::string idempotencyKey);

// Restore or logic error: buy-in and fee back to the player, their chips burned.
struct RefundArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string tournamentId;
  Amount buyIn = 0;
  Amount fee   = 0;
  Unit chipUnit;
  std::string session;
  std::string idempotencyKey;
};
JournalEntrySpec refund(const Meta& meta, const RefundArgs& a);

// A prize from the pool; the house covers what the pool lacks (overlay) in the same entry. `place`
// names the prize in its idempotency key, so a player may win several (knockouts, re-entries).
struct PrizeArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string tournamentId;
  std::string place;
  Amount amount = 0;
};
JournalEntrySpec prize(const Meta& meta, const PrizeArgs& a);

// The tournament is over: what is left in the pool goes to the house, the pool and the chip issuer
// close (every chip must have been burned).
JournalEntrySpec close(const Meta& meta, Unit unit, Unit chipUnit, const std::string& tournamentId);
} // namespace tournaments

namespace promo
{
// A promotional credit to available, or to the player's chips at a table (`tableId`).
JournalEntrySpec credit(const Meta& meta,
                        OwnerId player,
                        Unit unit,
                        const std::string& campaign,
                        Amount amount,
                        std::string idempotencyKey,
                        const std::optional<std::string>& tableId = std::nullopt);
JournalEntrySpec compensation(const Meta& meta, OwnerId player, Unit unit, Amount amount, std::string idempotencyKey);
// Positive: paid to the player; negative: taken back.
JournalEntrySpec payroll(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string idempotencyKey);
// One entry: sender → receiver (today two unrelated audit rows).
JournalEntrySpec p2pTransfer(const Meta& meta, OwnerId sender, OwnerId receiver, Unit unit, Amount amount, std::string idempotencyKey);
JournalEntrySpec managedFloat(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string idempotencyKey);
// Takes all of a managed player's available money back, read under the lock.
JournalEntrySpec managedFlush(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey);
} // namespace promo

namespace ops
{
// Staff edit of player_available. Positive credits, negative debits. Actor and comment required.
JournalEntrySpec manualAdjustment(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string idempotencyKey);
// Cut-over: opening balance of any player bucket from migration_opening.
JournalEntrySpec openingBalance(const Meta& meta, const AccountKey& account, Amount amount);
// The same with the caller's key: balances that arrive more than once per account (a starting grant,
// then a presaved balance).
JournalEntrySpec openingBalance(const Meta& meta, const AccountKey& account, Amount amount, std::string idempotencyKey);
} // namespace ops

namespace fx
{
// A player's money from one currency to another: two balanced halves through fx_position (one per
// currency). The rate is the caller's, kept in the entry's metadata.
struct ConvertArgs
{
  OwnerId player = 0;
  Unit from;
  Amount fromAmount = 0;
  Unit to;
  Amount toAmount = 0;
  std::string idempotencyKey;
};
JournalEntrySpec convert(const Meta& meta, const ConvertArgs& a);
} // namespace fx

} // namespace ledger::templates
