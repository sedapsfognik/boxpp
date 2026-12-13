#pragma once

// Tournaments (§4.4), promotions and transfers (§4.6), operational templates (§4.7). Each function
// builds the entry of the operation it is named after (tournament::boughtIn for TournamentBoughtIn,
// the endpoint /tournament/buy_in) from that operation's request.

#include "BalanceAdjusted.hpp"
#include "BalanceOpened.hpp"
#include "CompensationPaid.hpp"
#include "CurrencyConverted.hpp"
#include "ManagedFlushed.hpp"
#include "ManagedToppedUp.hpp"
#include "P2pTransferred.hpp"
#include "PayrollPaid.hpp"
#include "PromoCredited.hpp"
#include "TournamentBoughtIn.hpp"
#include "TournamentCashedOut.hpp"
#include "TournamentClosed.hpp"
#include "TournamentPrizeAwarded.hpp"
#include "TournamentRefunded.hpp"
#include "ledger/templates/common.h"

namespace ledger::templates
{

namespace tournament
{

// A tournament holds real money in tournament_pool(t) and the house's fee in house_fee_income, and
// issues its chips from tournament_chip_issuer(t) in the chip unit to player_in_play(session): the
// session is the game-session ref the chips sit on (the table id the game server uses).

// Register, rebuy or add-on: the buy-in → tournament_pool(t) (0 for a freeroll), the fee →
// house_fee_income in the buy-in's unit, the chips (0: none issued now) issued to the session. With
// `waitlist_entry_id` the entry pays first and closes; the rest goes back to available.
Result<JournalEntrySpec> boughtIn(const Meta& meta, const TournamentBoughtIn& request) noexcept;

// The player leaves the tournament table: every chip they hold there (in `money_config`, the chip
// unit) is burned and the account closed.
Result<JournalEntrySpec> cashedOut(const Meta& meta, const TournamentCashedOut& request) noexcept;

// Restore or logic error: buy-in and fee (in the buy-in's unit) back to the player, their chips
// (`chip_config`) burned.
Result<JournalEntrySpec> refunded(const Meta& meta, const TournamentRefunded& request) noexcept;

// A prize from the pool; the house covers what the pool lacks (overlay) in the same entry.
// `prize_id` names the prize in its idempotency key, so a player may win several (knockouts,
// re-entries).
Result<JournalEntrySpec> prizeAwarded(const Meta& meta, const TournamentPrizeAwarded& request) noexcept;

// The tournament is over: what is left in the pool goes to the house, the pool and the chip issuer
// close (every chip must have been burned).
Result<JournalEntrySpec> closed(const Meta& meta, const TournamentClosed& request) noexcept;
} // namespace tournament

namespace promo
{
// A promotional credit to available, or to the player's chips at a table (`table_id`).
Result<JournalEntrySpec> credited(const Meta& meta, const PromoCredited& request) noexcept;
} // namespace promo

namespace compensation
{
Result<JournalEntrySpec> paid(const Meta& meta, const CompensationPaid& request) noexcept;
} // namespace compensation

namespace payroll
{
// A positive amount is paid to the player, a negative one taken back.
Result<JournalEntrySpec> paid(const Meta& meta, const PayrollPaid& request) noexcept;
} // namespace payroll

namespace p2p
{
// One entry: sender → receiver (today two unrelated audit rows).
Result<JournalEntrySpec> transferred(const Meta& meta, const P2pTransferred& request) noexcept;
} // namespace p2p

namespace managed
{
Result<JournalEntrySpec> toppedUp(const Meta& meta, const ManagedToppedUp& request) noexcept;
// Takes all of a managed player's available money back, read under the lock.
Result<JournalEntrySpec> flushed(const Meta& meta, const ManagedFlushed& request) noexcept;
} // namespace managed

namespace balance
{
// Staff edit of player_available. A positive amount credits, a negative one debits. Actor and
// comment required (in `meta`).
Result<JournalEntrySpec> adjusted(const Meta& meta, const BalanceAdjusted& request) noexcept;
// Cut-over: the player's opening available balance from house_opening_balance, with the caller's
// key: balances that arrive more than once per account (a starting grant, then a presaved balance).
Result<JournalEntrySpec> opened(const Meta& meta, const BalanceOpened& request) noexcept;
// Opening balance of any player bucket, in the account's unit (the tests' and the cut-over's own
// funding; no endpoint opens a bucket other than available).
Result<JournalEntrySpec> opened(const Meta& meta, const AccountKey& account, const Funds& funds) noexcept;
// The same with the caller's key.
Result<JournalEntrySpec> opened(const Meta& meta, const AccountKey& account, const Funds& funds, std::string idempotencyKey) noexcept;
} // namespace balance

namespace currency
{
// A player's money from one currency to another: two balanced halves through house_fx_position (one per
// currency). The rate is the caller's, kept in the entry's metadata (`meta`).
Result<JournalEntrySpec> converted(const Meta& meta, const CurrencyConverted& request) noexcept;
} // namespace currency

} // namespace ledger::templates
