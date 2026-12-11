#pragma once

// Tournaments (§4.4), promotions and transfers (§4.6), operational templates (§4.7). Each function
// builds the entry of the operation it is named after (tournament::boughtIn for TournamentBoughtIn,
// the endpoint /tournament/buy_in).

#include "ledger/templates/common.h"

namespace ledger::templates
{

namespace tournament
{

// A tournament holds real money in tournament_pool(t) and the house's fee in house_fee_income, and
// issues its chips from tournament_chip_issuer(t) in the chip unit to player_in_play(session): the
// session is the game-session ref the chips sit on (the table id the game server uses).

struct BuyInArgs
{
  OwnerId player = 0;
  std::string tournamentId;
  std::optional<std::string> entryId = std::nullopt; // pays from this waitlist entry (closed; the rest back to available)
  Funds buyIn;                                       // → tournament_pool(t); may be 0 (a freeroll)
  Funds fee;                                         // → house_fee_income (the platform calls it rake), in the buy-in's unit
  std::string session;
  Funds chips;                     // the chips issued, in the chip unit; 0: none issued now
  std::string idempotencyKey = {}; // empty: the template's own key
};

// Register, rebuy or add-on.
Result<JournalEntrySpec> boughtIn(const Meta& meta, const BuyInArgs& a) noexcept;

// The player leaves the tournament table: every chip they hold there is burned and the account closed.
JournalEntrySpec
cashedOut(const Meta& meta, OwnerId player, Unit chipUnit, const std::string& tournamentId, const std::string& session, std::string idempotencyKey) noexcept;

// Restore or logic error: buy-in and fee back to the player, their chips burned.
struct RefundArgs
{
  OwnerId player = 0;
  std::string tournamentId;
  Funds buyIn;
  Funds fee; // in the buy-in's unit
  Unit chipUnit;
  std::string session;
  std::string idempotencyKey = {}; // empty: the template's own key
};

Result<JournalEntrySpec> refunded(const Meta& meta, const RefundArgs& a) noexcept;

// A prize from the pool; the house covers what the pool lacks (overlay) in the same entry. `place`
// names the prize in its idempotency key, so a player may win several (knockouts, re-entries).
struct PrizeArgs
{
  OwnerId player = 0;
  std::string tournamentId;
  std::string place;
  Funds funds;
};

JournalEntrySpec prizeAwarded(const Meta& meta, const PrizeArgs& a) noexcept;

// The tournament is over: what is left in the pool goes to the house, the pool and the chip issuer
// close (every chip must have been burned).
JournalEntrySpec closed(const Meta& meta, Unit unit, Unit chipUnit, const std::string& tournamentId) noexcept;
} // namespace tournament

namespace promo
{
// A promotional credit to available, or to the player's chips at a table (`tableId`).
JournalEntrySpec credited(const Meta& meta,
                          OwnerId player,
                          const std::string& campaign,
                          const Funds& funds,
                          std::string idempotencyKey,
                          const std::optional<std::string>& tableId = std::nullopt) noexcept;
} // namespace promo

namespace compensation
{
JournalEntrySpec paid(const Meta& meta, OwnerId player, const Funds& funds, std::string idempotencyKey) noexcept;
} // namespace compensation

namespace payroll
{
// A positive amount is paid to the player, a negative one taken back.
Result<JournalEntrySpec> paid(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string idempotencyKey) noexcept;
} // namespace payroll

namespace p2p
{
// One entry: sender → receiver (today two unrelated audit rows).
JournalEntrySpec transferred(const Meta& meta, OwnerId sender, OwnerId receiver, const Funds& funds, std::string idempotencyKey) noexcept;
} // namespace p2p

namespace managed
{
JournalEntrySpec toppedUp(const Meta& meta, OwnerId player, const Funds& funds, std::string idempotencyKey) noexcept;
// Takes all of a managed player's available money back, read under the lock.
JournalEntrySpec flushed(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey) noexcept;
} // namespace managed

namespace balance
{
// Staff edit of player_available. A positive amount credits, a negative one debits. Actor and
// comment required.
Result<JournalEntrySpec> adjusted(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string idempotencyKey) noexcept;
// Cut-over: opening balance of any player bucket from house_opening_balance, in the account's unit.
Result<JournalEntrySpec> opened(const Meta& meta, const AccountKey& account, const Funds& funds) noexcept;
// The same with the caller's key: balances that arrive more than once per account (a starting grant,
// then a presaved balance).
Result<JournalEntrySpec> opened(const Meta& meta, const AccountKey& account, const Funds& funds, std::string idempotencyKey) noexcept;
} // namespace balance

namespace currency
{
// A player's money from one currency to another: two balanced halves through house_fx_position (one per
// currency). The rate is the caller's, kept in the entry's metadata.
struct ConvertArgs
{
  OwnerId player = 0;
  Funds from;
  Funds to;
  std::string idempotencyKey = {}; // empty: the template's own key
};

Result<JournalEntrySpec> converted(const Meta& meta, const ConvertArgs& a) noexcept;
} // namespace currency

} // namespace ledger::templates
