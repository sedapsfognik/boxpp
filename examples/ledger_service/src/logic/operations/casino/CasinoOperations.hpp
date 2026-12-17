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
// src/service/<LedgerOperation>.cpp (LedgerService::planCasinoBetPlaced); this header keeps what they share.

#include "CasinoBetPlaced.hpp"
#include "CasinoBonusActivated.hpp"
#include "CasinoBonusSettled.hpp"
#include "CasinoBonusWinHeld.hpp"
#include "CasinoDepositReleased.hpp"
#include "CasinoDepositReserved.hpp"
#include "CasinoRolledBack.hpp"
#include "CasinoWinPaid.hpp"
#include "RolledBack.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"

#include <vector>

namespace ledger::operations::casino
{

// --- Rollback ----------------------------------------------------------------------------------
// The aggregator cancels earlier callbacks (bets, wins) of a round: their money goes back the other
// way in one entry. One leg (RolledBack, casino/RollbackLegs.hpp) per transfer a target made between
// a player-side account and the aggregator.

// --- The bonus wallet --------------------------------------------------------------------------
// A bonus's money (every Funds of a wallet request) must be in the bonus's money type and currency.

} // namespace ledger::operations::casino
