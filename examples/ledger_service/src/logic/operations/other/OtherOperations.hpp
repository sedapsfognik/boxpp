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
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"

#include <optional>

namespace ledger::operations
{

namespace tournament
{

// A tournament holds real money in tournament_pool(t) and the house's fee in house_fee_income, and
// issues its chips from tournament_chip_issuer(t) in the chips' money config to
// player_in_play(session): the session is the game-session ref the chips sit on (the table id the
// game server uses).

} // namespace tournament

namespace promo
{
} // namespace promo

namespace compensation
{
} // namespace compensation

namespace payroll
{
} // namespace payroll

namespace p2p
{
} // namespace p2p

namespace managed
{
} // namespace managed

namespace balance
{
// Opening balance of any account, in its own money (the tests' and the cut-over's own funding; no
// endpoint opens a bucket other than available): `amount` from house_opening_balance, keyed
// "opening:" + openedAccount.digest() unless the caller gives a key.
Result<JournalEntrySpec>
opened(const Account& openedAccount, const PositiveCents& amount, UpdateBalanceReason reason, const std::optional<IdempotencyKey>& key = std::nullopt) noexcept;
} // namespace balance

namespace currency
{
} // namespace currency

} // namespace ledger::operations
