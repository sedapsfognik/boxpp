#pragma once

// Casino (proposal §4.5, Appendix A). Bonus money and wagering progress live in the ledger
// (option 2): wagering progress is a non-cash unit (money type chart::kWagerMoneyType), so the
// requirement check, the payout and the forfeit happen in the bet's own journal entry, under the
// same lock. casino_service keeps rules, status and rounds in PostgreSQL.

#include "ledger/templates/common.h"

namespace ledger::templates::casino
{

struct BonusRef
{
  OwnerId player = 0;
  Unit unit;           // the bonus money's unit; wagering uses {kWagerMoneyType, unit.currency}
  std::string bonusId; // bonus uuid
};

Unit wagerUnit(Unit money);

struct ActivateArgs
{
  BonusRef bonus;
  std::string campaign;
  Amount bonusAmount      = 0; // house_bonus_expense(campaign) → player_bonus_locked(bonus)
  Amount wagerRequirement = 0; // 0 = no wagering
  Amount restrictedAmount = 0; // withdrawal policy v2: available → player_restricted(bonus)
};
JournalEntrySpec bonusActivate(const Meta& meta, const ActivateArgs& a);

struct BetArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string aggregator; // counterparty ref of casino_aggregator_clearing
  std::string roundId;
  std::string aggregatorTxId; // the callback id: idempotency key
  Amount stake = 0;
  std::optional<std::string> bonusId; // the player's live bonus, if any
  Amount maxWageringBet       = 0;    // cap of one bet's wagering contribution (0 = no cap)
  Amount completionCashoutCap = -1;   // max paid to real money on completion (-1 = no cap)
};
// Spending order: available, then restricted, then bonus money. If the bet completes the wagering
// requirement, the payout (up to the cap), the forfeit of the rest and the release of restricted
// money are part of the same entry, and the bonus accounts are closed.
JournalEntrySpec bet(const Meta& meta, const BetArgs& a);

enum class ClosedBonusRoute
{
  Completed,
  Dead
};

struct WinArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string aggregator;
  std::string roundId;
  std::string aggregatorTxId;
  Amount realAmount  = 0; // part of the win going to real money (the round's funding ratio)
  Amount bonusAmount = 0; // part going to bonus money
  std::optional<std::string> bonusId;
  // Where the bonus part goes if the bonus account is already closed: frozen at closure.
  ClosedBonusRoute ifClosed = ClosedBonusRoute::Dead;
  Amount completedHeadroom  = -1; // Completed: max still payable to real money (-1 = no cap)
};
JournalEntrySpec win(const Meta& meta, const WinArgs& a);

// Cancellation or expiry: the bonus money is forfeited, restricted money is released; both closed.
JournalEntrySpec bonusEnd(const Meta& meta, const BonusRef& bonus, const std::string& why);

} // namespace ledger::templates::casino
