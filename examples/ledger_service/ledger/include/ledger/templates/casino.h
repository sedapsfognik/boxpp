#pragma once

// Casino (proposal §4.5, Appendix A). Bonus money and wagering progress live in the ledger
// (option 2): wagering progress is a non-cash unit (money type MoneyType::Wager), so the
// requirement check, the payout and the forfeit happen in the bet's own journal entry, under the
// same lock. casino_service keeps rules, status and rounds in PostgreSQL.

#include "generated/cpp/enums/ClosedBonusRoute.hpp"
#include "ledger/templates/common.h"

#include <functional>
#include <vector>

namespace ledger::templates::casino
{

struct BonusRef
{
  OwnerId player = 0;
  Unit unit;           // the bonus money's unit; wagering uses {MoneyType::Wager, unit.currency}
  std::string bonusId; // bonus uuid
};

Unit wagerUnit(Unit money);

struct ActivateArgs
{
  BonusRef bonus;
  std::string campaign;
  Funds bonusAmount;                     // house_bonus_expense(campaign) → player_bonus_locked(bonus), in the bonus's unit
  Amount wagerRequirement = 0;           // in the bonus's WAGER unit; 0 = no wagering
  std::optional<Funds> restrictedAmount; // withdrawal policy v2: available → player_restricted(bonus), in the bonus's unit
};
Result<JournalEntrySpec> bonusActivate(const Meta& meta, const ActivateArgs& a);

struct BetArgs
{
  OwnerId player = 0;
  std::string aggregator; // counterparty ref of casino_aggregator_clearing
  std::string roundId;
  std::string aggregatorTxId; // the callback id: idempotency key
  Funds stake;
  std::optional<std::string> bonusId;  // the player's live bonus, if any
  Amount maxWageringBet       = 0;     // cap of one bet's wagering contribution, in the stake's unit (0 = no cap)
  Amount completionCashoutCap = -1;    // max paid to real money on completion, in the stake's unit (-1 = no cap)
  bool partial                = false; // no bonus only: take what available holds, up to the stake (CasinoWageringBet)
};
// Spending order: available, then restricted, then bonus money. If the bet completes the wagering
// requirement, the payout (up to the cap), the forfeit of the rest and the release of restricted
// money are part of the same entry, and the bonus accounts are closed.
Result<JournalEntrySpec> bet(const Meta& meta, const BetArgs& a);

// Where a win goes when its (ledger-held) bonus has ended: the spec's enum.
using ClosedBonusRoute = ledger_api::ClosedBonusRoute;

struct WinArgs
{
  OwnerId player = 0;
  std::string aggregator;
  std::string roundId;
  std::string aggregatorTxId;
  Funds realAmount;                 // part of the win going to real money (the round's funding ratio); may be 0
  std::optional<Funds> bonusAmount; // part going to bonus money, in the same unit
  std::optional<std::string> bonusId;
  // Where the bonus part goes if the bonus account is already closed: frozen at closure.
  ClosedBonusRoute ifClosed = ClosedBonusRoute::Dead;
  Amount completedHeadroom  = -1; // Completed: max still payable to real money, in the win's unit (-1 = no cap)
};
// A win of 0 (a lost round the aggregator reports) posts nothing: the outcome is NothingToPost.
Result<JournalEntrySpec> win(const Meta& meta, const WinArgs& a);

// --- Rollback ----------------------------------------------------------------------------------
// The aggregator cancels earlier callbacks (bets, wins) of a round: their money goes back the other
// way in one entry. One leg per player account a target moved money between and the aggregator.

struct RolledBack
{
  AccountType account{}; // the player-side account type (available, restricted, bonus winnings, forfeit)
  Amount toPlayer = 0;   // what the target moved to it (> 0, a win) or from it (< 0, a stake)
};

// The legs of a posted casino entry (its transfers with the aggregator on one side). `keyOf` gives
// an account id's key.
std::vector<RolledBack> legsOf(const JournalEntryRecord& entry, const std::function<std::optional<AccountKey>(AccountId)>& keyOf);

struct RollbackArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string aggregator;
  std::string roundId;
  std::string aggregatorTxId;                // the rollback's own callback id: idempotency key
  std::optional<std::string> bonusId;        // wallet v2: the bonus that owned the targets
  std::vector<std::string> targetTxIds;      // linked to the entry
  std::vector<JournalEntryId> targetEntries; // the targets' entries: each is rolled back at most once
  std::vector<RolledBack> legs;              // of every target
};
// Stakes come back to where they came from; wins go back to the aggregator. Taking back more than
// available holds makes the rest a debt (player_receivable), as today's balance could go negative.
// With a wallet v2 bonus: on a live bonus everything is mirrored (a held win already spent is
// refused: InsufficientFunds); once it settled, principal comes back free, the part a stake took
// from held winnings is paid within the allowance (the rest forfeited) after a completion and
// forfeited after a cancel, and a win is taken back from the forfeit after a cancel (refused after a
// completion: it was paid out).
JournalEntrySpec rollback(const Meta& meta, const RollbackArgs& a);

// Cancellation or expiry: the bonus money is forfeited, restricted money is released; both closed.
JournalEntrySpec bonusEnd(const Meta& meta, const BonusRef& bonus, const std::string& why);

// --- Bonus wallet v2 (production: the bonus money lives in the casino) -------------------------
// The ledger holds the player's real money a bonus restricts and the bonus's cash-out allowance:
//   player_restricted(deposit → bonus)  the qualifying deposit D (the principal);
//   player_bonus_winnings(bonus)        real winnings held while the bonus is live;
//   bonus_allowance(bonus)              what the bonus may still pay into real money (ALLOWANCE unit);
//   bonus_live(bonus), bonus_live_slot  1 while live (SLOT unit); the slot is one per player and currency.
// A bonus is Active while bonus_live holds 1; after it settles, Completed if its allowance is still
// open, Cancelled if not. Wagering, the bonus balance and the rules stay in casino_service.
namespace wallet
{

// A bonus's wallet: its player, the unit of its money (every Funds passed with it must be in it) and
// the bonus.
struct Owner
{
  OwnerId player = 0;
  Unit unit;
  std::string bonusId;
};

Unit allowanceUnit(Unit money);
// The live-bonus slot's unit: one slot per player and currency.
Unit slotUnit(Currency currency);

// At deposit approval (or the casino's reserve call): D leaves available for the deposit's
// reservation. Idempotent per deposit.
JournalEntrySpec reserveDeposit(const Meta& meta, OwnerId player, const std::string& depositUuid, const Funds& funds);
// The bonus was not granted: the reservation goes back to available and closes. Refused once a bonus
// took it.
JournalEntrySpec releaseDeposit(const Meta& meta, OwnerId player, Unit unit, const std::string& depositUuid);

struct ActivateArgs
{
  Owner owner;
  std::optional<std::string> depositUuid; // its reservation becomes the bonus's principal
  std::optional<Funds> cashoutCap;        // fixed mode: the cap (e.g. 5×D); freespin mode: none, frozen at settlement
};
// Refused while another bonus of the player is live, or when the reservation was released.
Result<JournalEntrySpec> activate(const Meta& meta, const ActivateArgs& a);

struct StakeArgs
{
  Owner owner;
  std::string aggregator;
  std::string roundId;
  std::string aggregatorTxId;
  Funds stake;
  bool partial = false; // CasinoWageringBet: take what the real wallet holds, the casino covers the rest
};
// Principal first, then free money, then held winnings. Refused unless the bonus is Active.
Result<JournalEntrySpec> stake(const Meta& meta, const StakeArgs& a);

struct WinArgs
{
  Owner owner;
  std::string aggregator;
  std::string roundId;
  std::string aggregatorTxId;
  Funds funds;
};
// Active: held. Completed: paid within the allowance, the rest forfeited. Cancelled: forfeited.
Result<JournalEntrySpec> win(const Meta& meta, const WinArgs& a);

// A poker or tournament win while the bonus is live: `funds` of available become held winnings.
Result<JournalEntrySpec> hold(const Meta& meta, const Owner& owner, const Funds& funds, std::string idempotencyKey);

struct SettleArgs
{
  Owner owner;
  std::string campaign;   // house_bonus_expense(campaign) pays the bonus money that becomes real
  std::string externalId; // idempotency: "wallet:{bonus}:settle:{externalId}"
  Funds bonusBalance;     // the casino's bonus balance being settled
  bool completed = true;
  std::optional<Funds> cashoutCap; // freespin mode: the cap, frozen now
};
// Live bonus, completed: released = min(winnings + bonus, allowance); held winnings first, then
// bonus money (from the campaign's expense); the rest of the winnings is forfeited; the principal is
// unlocked in full. Cancelled: winnings forfeited, principal unlocked, allowance closed. Either way
// the bonus is no longer live. A settled bonus (late wins, refunds) pays the bonus balance within
// what is left of the allowance; NothingToPost when nothing is.
Result<JournalEntrySpec> settle(const Meta& meta, const SettleArgs& a);

} // namespace wallet

} // namespace ledger::templates::casino
