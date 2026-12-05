#pragma once

// Tournaments (§4.4), promotions and transfers (§4.6), operational templates (§4.7).

#include "ledger/templates/common.h"

namespace ledger::templates
{

namespace tournaments
{
// player → tournament_pool(t) : buyIn, player → house_fee_income : fee.
JournalEntrySpec registerPlayer(const Meta& meta, OwnerId player, Unit unit, const std::string& tournamentId, Amount buyIn, Amount fee);
// Unregistration / cancellation: buy-in and fee back to the player.
JournalEntrySpec unregisterPlayer(const Meta& meta, OwnerId player, Unit unit, const std::string& tournamentId, Amount buyIn, Amount fee);
// Guaranteed prize pool top-up by the house.
JournalEntrySpec overlay(const Meta& meta, Unit unit, const std::string& tournamentId, Amount amount);
// Prize to one winner. `lastPrize` closes the pool, which must then be empty (invariant I7).
JournalEntrySpec awardPrize(const Meta& meta, OwnerId player, Unit unit, const std::string& tournamentId, Amount amount, bool lastPrize);
} // namespace tournaments

namespace promo
{
JournalEntrySpec credit(const Meta& meta, OwnerId player, Unit unit, const std::string& campaign, Amount amount, std::string idempotencyKey);
JournalEntrySpec compensation(const Meta& meta, OwnerId player, Unit unit, Amount amount, std::string idempotencyKey);
// Positive: paid to the player; negative: taken back.
JournalEntrySpec payroll(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string idempotencyKey);
// One entry: sender → receiver (today two unrelated audit rows).
JournalEntrySpec p2pTransfer(const Meta& meta, OwnerId sender, OwnerId receiver, Unit unit, Amount amount, std::string idempotencyKey);
JournalEntrySpec managedFloat(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string idempotencyKey);
} // namespace promo

namespace ops
{
// Staff edit of player_available. Positive credits, negative debits. Actor and comment required.
JournalEntrySpec manualAdjustment(const Meta& meta, OwnerId player, Unit unit, Amount signedAmount, std::string idempotencyKey);
// Cut-over: opening balance of any player bucket from migration_opening.
JournalEntrySpec openingBalance(const Meta& meta, const AccountKey& account, Amount amount);
} // namespace ops

} // namespace ledger::templates
