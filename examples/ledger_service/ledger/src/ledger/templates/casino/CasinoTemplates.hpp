#pragma once

// Casino (proposal §4.5, Appendix A): the casino aggregator's callbacks and the casino bonus wallet.
// A bonus's money and its wagering live in casino_service; the ledger holds the player's real money a
// bonus restricts and the bonus's cash-out allowance (its CasinoWallet,
// protocol/spec/models/core/CasinoWallet.yaml):
//   player_bonus_deposit(deposit → bonus)  the qualifying deposit (the principal);
//   player_bonus_winnings(bonus)           real winnings held while the bonus is live;
//   bonus_allowance(bonus)                 what the bonus may still pay into real money (money type Allowance);
//   bonus_live(bonus), bonus_live_slot     1 while live (money type BonusSlot); the slot is one per player and currency.
// A bonus is Active while bonus_live holds 1; after it settles, Completed if its allowance is still
// open, Cancelled if not.
//
// Each function builds the entry of the operation it is named after from that operation's validated
// request (casino::betPlaced takes CasinoBetPlaced, the endpoint /casino/bet/place). The reason is
// the request's when it has one, else the operation's own. Each is in its own file,
// ledger/src/templates/casino/<JournalTemplate>.cpp (CasinoBetPlaced.cpp).

#include "CasinoBetPlaced.hpp"
#include "CasinoBonusActivated.hpp"
#include "CasinoBonusSettled.hpp"
#include "CasinoBonusWinHeld.hpp"
#include "CasinoDepositReleased.hpp"
#include "CasinoDepositReserved.hpp"
#include "CasinoRolledBack.hpp"
#include "CasinoWinPaid.hpp"
#include "JournalEntryData.hpp"
#include "RolledBack.hpp"
#include "ledger/templates/Common.hpp"

#include <functional>
#include <optional>
#include <vector>

namespace ledger::templates::casino
{

using ::RolledBack;

// The bonus wallet's money configs: its allowance counts in money type Allowance of the bonus's
// currency, its live markers in BonusSlot (one slot per player and currency).
MoneyConfig allowanceMoneyConfig(const MoneyConfig& moneyConfig) noexcept;
MoneyConfig slotMoneyConfig(Currency currency) noexcept;

// Without a bonus: available → the aggregator. With one (`bonus_id`): its deposit first, then
// available, then held winnings; refused unless the bonus is Active. `partial` (CasinoWageringBet):
// take what the real wallet holds, the casino covers the rest.
Result<JournalEntrySpec> betPlaced(const CasinoBetPlaced& request) noexcept;

// Without a bonus: the aggregator → available; a win of 0 (a lost round) posts nothing
// (NothingToPost). With one: Active, held; Completed, paid within the allowance, the rest
// forfeited; Cancelled, forfeited.
Result<JournalEntrySpec> winPaid(const CasinoWinPaid& request) noexcept;

// --- Rollback ----------------------------------------------------------------------------------
// The aggregator cancels earlier callbacks (bets, wins) of a round: their money goes back the other
// way in one entry. One leg (RolledBack) per transfer a target made between a player-side account
// and the aggregator.

// The legs of a posted casino entry (its transfers with the aggregator on one side). `accountOf`
// gives the account of a stored account id (nullopt: unknown, the transfer is skipped).
std::vector<RolledBack> legsOf(const JournalEntryData& entry, const std::function<std::optional<Account>(const AccountId&)>& accountOf) noexcept;

// Stakes come back to where they came from; wins go back to the aggregator. Taking back more than
// available holds makes the rest a debt (player_debt), as today's balance could go negative. With a
// bonus: on a live bonus everything is mirrored (a held win already spent is refused:
// InsufficientFunds); once it settled, the deposit comes back free, the part a stake took from held
// winnings is paid within the allowance (the rest forfeited) after a completion and forfeited after
// a cancel, and a win is taken back from the forfeit after a cancel (refused after a completion: it
// was paid out).
// What the handler looked up before posting: `legs`, of every target (legsOf), and
// `targetEntries`, the targets' entries (each is rolled back at most once).
Result<JournalEntrySpec>
rolledBack(const CasinoRolledBack& request, const std::vector<RolledBack>& legs, const std::vector<JournalEntryId>& targetEntries) noexcept;

// --- The bonus wallet --------------------------------------------------------------------------
// A bonus's money (every Funds of a wallet request) must be in the bonus's money type and currency.

// At deposit approval (or the casino's reserve call): the deposit leaves available for its
// reservation. Idempotent per deposit. Reason CasinoDepositReserved.
Result<JournalEntrySpec> depositReserved(const CasinoDepositReserved& request) noexcept;
// The bonus was not granted: the reservation goes back to available and closes. Refused once a bonus
// took it. Reason CasinoDepositReleased.
Result<JournalEntrySpec> depositReleased(const CasinoDepositReleased& request) noexcept;

// The deposit's reservation (`deposit_id`, if any) becomes the bonus's principal; `cashout_cap`:
// fixed mode, the cap (e.g. 5×D); freespin mode, none, frozen at settlement. Refused while another
// bonus of the player is live, or when the reservation was released. Reason CasinoBonusActivated.
Result<JournalEntrySpec> bonusActivated(const CasinoBonusActivated& request) noexcept;

// A poker or tournament win while the bonus is live: `funds` of available become held winnings.
Result<JournalEntrySpec> bonusWinHeld(const CasinoBonusWinHeld& request) noexcept;

// Live bonus, completed: released = min(winnings + bonus, allowance); held winnings first, then
// bonus money (from the campaign's expense, house_bonus_expense(campaign_id)); the rest of the
// winnings is forfeited; the principal is unlocked in full. Cancelled: winnings forfeited, principal
// unlocked, allowance closed. Either way the bonus is no longer live. A settled bonus (late wins,
// refunds) pays the bonus balance within what is left of the allowance; NothingToPost when nothing
// is. Idempotent per "wallet:{bonus}:settle:{settlement_id}"; `cashout_cap` (freespin mode): the
// cap, frozen now. Reason CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).
Result<JournalEntrySpec> bonusSettled(const CasinoBonusSettled& request) noexcept;

} // namespace ledger::templates::casino
