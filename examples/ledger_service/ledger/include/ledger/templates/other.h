#pragma once

// Tournaments (§4.4), promotions and transfers (§4.6), operational templates (§4.7).

#include "ledger/templates/common.h"

namespace ledger::templates
{

namespace tournaments
{
// player → tournament_pool(t) : buyIn, player → house_fee_income : fee. Both in one unit.
Result<JournalEntrySpec> registerPlayer(const Meta& meta, OwnerId player, const std::string& tournamentId, const Funds& buyIn, const Funds& fee);
// Unregistration / cancellation: buy-in and fee back to the player.
Result<JournalEntrySpec> unregisterPlayer(const Meta& meta, OwnerId player, const std::string& tournamentId, const Funds& buyIn, const Funds& fee);
// Guaranteed prize pool top-up by the house.
JournalEntrySpec overlay(const Meta& meta, const std::string& tournamentId, const Funds& funds);
// Prize to one winner. `lastPrize` closes the pool, which must then be empty (invariant I7).
JournalEntrySpec awardPrize(const Meta& meta, OwnerId player, const std::string& tournamentId, const Funds& funds, bool lastPrize);

// --- Pool and chips (today's game-server flow, with the money it implies booked) ---------------
// A tournament holds real money in tournament_pool(t) and the house's fee in house_fee_income, and
// issues its chips from tournament_chip_issuer(t) in the chip unit to player_in_play(session): the
// session is the game-session ref the chips sit on (the table id the game server uses).

struct BuyInArgs
{
  OwnerId player = 0;
  std::string tournamentId;
  std::optional<std::string> entryId; // pays from this waitlist entry (closed; the rest back to available)
  Funds buyIn;                        // → tournament_pool(t); may be 0 (a freeroll)
  Funds fee;                          // → house_fee_income (the platform calls it rake), in the buy-in's unit
  std::string session;
  Funds chips; // the chips issued, in the chip unit; 0: none issued now
  std::string idempotencyKey;
};
Result<JournalEntrySpec> buyIn(const Meta& meta, const BuyInArgs& a);

// Chips issued (a positive amount) or burned (negative) for a player during the tournament.
Result<JournalEntrySpec>
chips(const Meta& meta, OwnerId player, const std::string& tournamentId, const std::string& session, const Funds& signedChips, std::string idempotencyKey);
// The player leaves the tournament table: every chip they hold there is burned and the account closed.
JournalEntrySpec
burnChips(const Meta& meta, OwnerId player, Unit chipUnit, const std::string& tournamentId, const std::string& session, std::string idempotencyKey);

// Restore or logic error: buy-in and fee back to the player, their chips burned.
struct RefundArgs
{
  OwnerId player = 0;
  std::string tournamentId;
  Funds buyIn;
  Funds fee; // in the buy-in's unit
  Unit chipUnit;
  std::string session;
  std::string idempotencyKey;
};
Result<JournalEntrySpec> refund(const Meta& meta, const RefundArgs& a);

// A prize from the pool; the house covers what the pool lacks (overlay) in the same entry. `place`
// names the prize in its idempotency key, so a player may win several (knockouts, re-entries).
struct PrizeArgs
{
  OwnerId player = 0;
  std::string tournamentId;
  std::string place;
  Funds funds;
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
                        const std::string& campaign,
                        const Funds& funds,
                        std::string idempotencyKey,
                        const std::optional<std::string>& tableId = std::nullopt);
JournalEntrySpec compensation(const Meta& meta, OwnerId player, const Funds& funds, std::string idempotencyKey);
// A positive amount is paid to the player, a negative one taken back.
Result<JournalEntrySpec> payroll(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string idempotencyKey);
// One entry: sender → receiver (today two unrelated audit rows).
JournalEntrySpec p2pTransfer(const Meta& meta, OwnerId sender, OwnerId receiver, const Funds& funds, std::string idempotencyKey);
Result<JournalEntrySpec> managedFloat(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string idempotencyKey);
// Takes all of a managed player's available money back, read under the lock.
JournalEntrySpec managedFlush(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey);
} // namespace promo

namespace ops
{
// Staff edit of player_available. A positive amount credits, a negative one debits. Actor and
// comment required.
Result<JournalEntrySpec> manualAdjustment(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string idempotencyKey);
// Cut-over: opening balance of any player bucket from migration_opening, in the account's unit.
Result<JournalEntrySpec> openingBalance(const Meta& meta, const AccountKey& account, const Funds& funds);
// The same with the caller's key: balances that arrive more than once per account (a starting grant,
// then a presaved balance).
Result<JournalEntrySpec> openingBalance(const Meta& meta, const AccountKey& account, const Funds& funds, std::string idempotencyKey);
} // namespace ops

namespace fx
{
// A player's money from one currency to another: two balanced halves through fx_position (one per
// currency). The rate is the caller's, kept in the entry's metadata.
struct ConvertArgs
{
  OwnerId player = 0;
  Funds from;
  Funds to;
  std::string idempotencyKey;
};
Result<JournalEntrySpec> convert(const Meta& meta, const ConvertArgs& a);
} // namespace fx

} // namespace ledger::templates
