#pragma once

// Tournaments (§4.4), promotions and transfers (§4.6), operational operations (§4.7). Each function
// builds the entry of the operation it is named after (tournament::boughtIn for TournamentBoughtIn,
// the endpoint /tournament/buy_in) from that operation's validated request alone: the reason, actor
// and comment come from the request when it has them, otherwise the operation's own reason.

#include "Account.hpp"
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
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"

#include <optional>

namespace ledger::operations
{

namespace tournament
{

// A tournament holds real money in tournament_pool(t) and the house's fee in house_fee_income, and
// issues its chips from tournament_chip_issuer(t) in the chips' money config to
// player_in_play(session): the session is the game-session ref the chips sit on (the table id the
// game server uses).

// Register, rebuy or add-on (the request's reason): the buy-in → tournament_pool(t) (0 for a
// freeroll), the fee → house_fee_income in the buy-in's money config, the chips (0: none issued now) issued
// to the session. With `waitlist_entry_id` the entry pays first and closes; the rest goes back to
// available.
Result<JournalEntrySpec> boughtIn(const TournamentBoughtIn& request) noexcept;

// The player leaves the tournament table (TournamentCashout): every chip they hold there (in
// `money_config`, the chips' money config) is burned and the account closed.
Result<JournalEntrySpec> cashedOut(const TournamentCashedOut& request) noexcept;

// Restore or logic error (the request's reason): buy-in and fee (in the buy-in's money config) back to the
// player, their chips (`chip_config`) burned.
Result<JournalEntrySpec> refunded(const TournamentRefunded& request) noexcept;

// A prize from the pool (AwardTournamentPrizes); the house covers what the pool lacks (overlay) in
// the same entry. `prize_id` names the prize in its idempotency key, so a player may win several
// (knockouts, re-entries).
Result<JournalEntrySpec> prizeAwarded(const TournamentPrizeAwarded& request) noexcept;

// The tournament is over (TournamentClosed): what is left in the pool goes to the house, the pool
// and the chip issuer close (every chip must have been burned).
Result<JournalEntrySpec> closed(const TournamentClosed& request) noexcept;
} // namespace tournament

namespace promo
{
// A promotional credit to available, or to the player's chips at a table (`table_id`).
Result<JournalEntrySpec> credited(const PromoCredited& request) noexcept;
} // namespace promo

namespace compensation
{
Result<JournalEntrySpec> paid(const CompensationPaid& request) noexcept;
} // namespace compensation

namespace payroll
{
// A positive amount is paid to the player, a negative one taken back.
Result<JournalEntrySpec> paid(const PayrollPaid& request) noexcept;
} // namespace payroll

namespace p2p
{
// One entry: sender → receiver (TransferMoneyP2P; today two unrelated audit rows).
Result<JournalEntrySpec> transferred(const P2pTransferred& request) noexcept;
} // namespace p2p

namespace managed
{
// ManagedPlayerTopUp: house_managed_float → available.
Result<JournalEntrySpec> toppedUp(const ManagedToppedUp& request) noexcept;
// ManagedPlayerFlushBalance: all of a managed player's available money back, read under the lock.
Result<JournalEntrySpec> flushed(const ManagedFlushed& request) noexcept;
} // namespace managed

namespace balance
{
// Staff edit of player_available. A positive amount credits, a negative one debits. The request's
// actor and comment go on the entry.
Result<JournalEntrySpec> adjusted(const BalanceAdjusted& request) noexcept;
// Cut-over: the player's opening available balance from house_opening_balance, with the caller's
// key: balances that arrive more than once per account (a starting grant, then a presaved balance).
Result<JournalEntrySpec> opened(const BalanceOpened& request) noexcept;
// Opening balance of any account, in its own money (the tests' and the cut-over's own funding; no
// endpoint opens a bucket other than available): `amount` from house_opening_balance, keyed
// "opening:" + openedAccount.digest() unless the caller gives a key.
Result<JournalEntrySpec>
opened(const Account& openedAccount, const PositiveCents& amount, UpdateBalanceReason reason, const std::optional<IdempotencyKey>& key = std::nullopt) noexcept;
} // namespace balance

namespace currency
{
// A player's money from one currency to another (CurrencyConverted): two balanced halves through
// house_fx_position (one per currency). The caller's rate is kept in the entry's metadata.
Result<JournalEntrySpec> converted(const CurrencyConverted& request) noexcept;
} // namespace currency

} // namespace ledger::operations
