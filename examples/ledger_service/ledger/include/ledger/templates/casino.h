#pragma once

// Casino (proposal §4.5, Appendix A): the casino aggregator's callbacks and the casino bonus wallet.
// A bonus's money and its wagering live in casino_service; the ledger holds the player's real money a
// bonus restricts and the bonus's cash-out allowance:
//   player_bonus_deposit(deposit → bonus)  the qualifying deposit (the principal);
//   player_bonus_winnings(bonus)           real winnings held while the bonus is live;
//   bonus_allowance(bonus)                 what the bonus may still pay into real money (ALLOWANCE unit);
//   bonus_live(bonus), bonus_live_slot     1 while live (SLOT unit); the slot is one per player and currency.
// A bonus is Active while bonus_live holds 1; after it settles, Completed if its allowance is still
// open, Cancelled if not.
//
// Each function builds the entry of the operation it is named after (casino::betPlaced for
// CasinoBetPlaced, the endpoint /casino/bet/place).

#include "StoredEntry.hpp"
#include "ledger/templates/common.h"

#include <functional>
#include <vector>

namespace ledger::templates::casino
{

// A bonus's wallet: its player, the unit of its money (every Funds passed with it must be in it) and
// the bonus.
struct Owner
{
  OwnerId player = 0;
  Unit unit;
  std::string bonusId;
};

Unit allowanceUnit(Unit money) noexcept;
// The live-bonus slot's unit: one slot per player and currency.
Unit slotUnit(Currency currency) noexcept;

struct BetArgs
{
  OwnerId player = 0;
  std::string aggregator; // counterparty ref of casino_aggregator_clearing
  std::string roundId;
  std::string aggregatorTxId; // the callback id: idempotency key
  Funds stake;
  std::optional<std::string> bonusId = std::nullopt; // the live bonus that owns the round, if any
  bool partial                       = false;        // CasinoWageringBet: take what the real wallet holds, the casino covers the rest
};

// Without a bonus: available → the aggregator. With one: its deposit first, then available, then
// held winnings; refused unless the bonus is Active.
Result<JournalEntrySpec> betPlaced(const Meta& meta, const BetArgs& a) noexcept;

struct WinArgs
{
  OwnerId player = 0;
  std::string aggregator;
  std::string roundId;
  std::string aggregatorTxId;
  Funds funds;
  std::optional<std::string> bonusId = std::nullopt;
};

// Without a bonus: the aggregator → available; a win of 0 (a lost round) posts nothing
// (NothingToPost). With one: Active, held; Completed, paid within the allowance, the rest
// forfeited; Cancelled, forfeited.
Result<JournalEntrySpec> winPaid(const Meta& meta, const WinArgs& a) noexcept;

// --- Rollback ----------------------------------------------------------------------------------
// The aggregator cancels earlier callbacks (bets, wins) of a round: their money goes back the other
// way in one entry. One leg per player account a target moved money between and the aggregator.

struct RolledBack
{
  AccountType account{}; // the player-side account type (available, bonus deposit, bonus winnings, forfeit)
  Amount toPlayer = 0;   // what the target moved to it (> 0, a win) or from it (< 0, a stake)
};

// The legs of a posted casino entry (its transfers with the aggregator on one side). `keyOf` gives
// an account id's key.
std::vector<RolledBack> legsOf(const StoredEntry& entry, const std::function<std::optional<AccountKey>(AccountId)>& keyOf) noexcept;

struct RollbackArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string aggregator;
  std::string roundId;
  std::string aggregatorTxId;                               // the rollback's own callback id: idempotency key
  std::optional<std::string> bonusId        = std::nullopt; // the bonus that owned the targets
  std::vector<std::string> targetTxIds      = {};           // linked to the entry
  std::vector<JournalEntryId> targetEntries = {};           // the targets' entries: each is rolled back at most once
  std::vector<RolledBack> legs              = {};           // of every target
};

// Stakes come back to where they came from; wins go back to the aggregator. Taking back more than
// available holds makes the rest a debt (player_debt), as today's balance could go negative. With a
// bonus: on a live bonus everything is mirrored (a held win already spent is refused:
// InsufficientFunds); once it settled, the deposit comes back free, the part a stake took from held
// winnings is paid within the allowance (the rest forfeited) after a completion and forfeited after
// a cancel, and a win is taken back from the forfeit after a cancel (refused after a completion: it
// was paid out).
JournalEntrySpec rolledBack(const Meta& meta, const RollbackArgs& a) noexcept;

// --- The bonus wallet --------------------------------------------------------------------------

// At deposit approval (or the casino's reserve call): the deposit leaves available for its
// reservation. Idempotent per deposit.
JournalEntrySpec depositReserved(const Meta& meta, OwnerId player, const std::string& depositUuid, const Funds& funds) noexcept;
// The bonus was not granted: the reservation goes back to available and closes. Refused once a bonus
// took it.
JournalEntrySpec depositReleased(const Meta& meta, OwnerId player, Unit unit, const std::string& depositUuid) noexcept;

struct ActivateArgs
{
  Owner owner;
  std::optional<std::string> depositUuid = std::nullopt; // its reservation becomes the bonus's principal
  std::optional<Funds> cashoutCap        = std::nullopt; // fixed mode: the cap (e.g. 5×D); freespin mode: none, frozen at settlement
};

// Refused while another bonus of the player is live, or when the reservation was released.
Result<JournalEntrySpec> bonusActivated(const Meta& meta, const ActivateArgs& a) noexcept;

// A poker or tournament win while the bonus is live: `funds` of available become held winnings.
Result<JournalEntrySpec> bonusWinHeld(const Meta& meta, const Owner& owner, const Funds& funds, std::string idempotencyKey) noexcept;

struct SettleArgs
{
  Owner owner;
  std::string campaign;   // house_bonus_expense(campaign) pays the bonus money that becomes real
  std::string externalId; // idempotency: "wallet:{bonus}:settle:{externalId}"
  Funds bonusBalance;     // the casino's bonus balance being settled
  bool completed                  = true;
  std::optional<Funds> cashoutCap = std::nullopt; // freespin mode: the cap, frozen now
};

// Live bonus, completed: released = min(winnings + bonus, allowance); held winnings first, then
// bonus money (from the campaign's expense); the rest of the winnings is forfeited; the principal is
// unlocked in full. Cancelled: winnings forfeited, principal unlocked, allowance closed. Either way
// the bonus is no longer live. A settled bonus (late wins, refunds) pays the bonus balance within
// what is left of the allowance; NothingToPost when nothing is.
Result<JournalEntrySpec> bonusSettled(const Meta& meta, const SettleArgs& a) noexcept;

} // namespace ledger::templates::casino
