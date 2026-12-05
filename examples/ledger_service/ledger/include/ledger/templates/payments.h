#pragma once

// Deposits, withdrawals, chargebacks and debt (proposal §4.1, §4.2, Appendix C §C.3).
// Idempotency key of a payment entry: "{transaction uuid}:{money-moving state}".

#include "ledger/templates/common.h"

namespace ledger::templates::payments
{

struct DepositArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string provider; // counterparty ref of provider_clearing
  Amount amount = 0;    // credited to the player
  std::string transactionUuid;
  std::optional<std::string> stateRowId;
  std::string state       = "deposit_approved";
  Amount houseAbsorbedFee = 0; // fee the house pays the provider (house_psp_fee_expense)
};

// provider → player_receivable (repays debt first) and the rest → player_available.
JournalEntrySpec depositApprove(const Meta& meta, const DepositArgs& a);
// provider → player_deposit_hold(transaction), held for PRM review.
JournalEntrySpec depositHold(const Meta& meta, const DepositArgs& a);
// PRM approved: the whole hold → receivable (debt) / available; closes the hold.
JournalEntrySpec depositHoldRelease(const Meta& meta, const DepositArgs& a);
// PRM refunded to the payer: the whole hold → provider; closes the hold.
JournalEntrySpec depositHoldRefund(const Meta& meta, const DepositArgs& a);

struct WithdrawalArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string provider;
  Amount amount = 0; // total that leaves player_pending_withdrawal
  std::string transactionUuid;
  std::optional<std::string> stateRowId;
  std::string state;
  Amount feeToHouse = 0;  // withdrawalPaid: part kept by the house
  Amount tax        = 0;  // withdrawalPaid: part withheld for a tax authority
  std::string taxCountry; // required when tax > 0
  // withdrawalRequest: winnings of an old casino bonus the player gives up to withdraw (the quote
  // they confirmed), forfeited in the same entry (house_bonus_forfeit).
  Amount bonusForfeiture = 0;
};

JournalEntrySpec withdrawalRequest(const Meta& meta, const WithdrawalArgs& a);
// Provider's success webhook: the money leaves the house.
JournalEntrySpec withdrawalPaid(const Meta& meta, const WithdrawalArgs& a);
// Cancel by player/PRM/risk, provider decline: back to available.
JournalEntrySpec withdrawalReturn(const Meta& meta, const WithdrawalArgs& a);
// PRM decline: still the player's money, but withheld (terminal).
JournalEntrySpec withdrawalWithhold(const Meta& meta, const WithdrawalArgs& a);

struct ChargebackArgs
{
  OwnerId player = 0;
  Unit unit;
  std::string provider;
  Amount amount = 0;
  std::string transactionUuid;
  std::string providerStatus; // part of the idempotency key
};

// Takes back what the player still has; the rest becomes debt (player_receivable < 0).
JournalEntrySpec chargeback(const Meta& meta, const ChargebackArgs& a);
// Writes off the whole debt (house_bad_debt_expense). Requires actor and comment.
JournalEntrySpec debtWriteOff(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey);
// Confiscation from available, pending withdrawal or a withheld account. Requires actor and comment.
JournalEntrySpec confiscate(const Meta& meta, const AccountKey& from, Amount amount, std::string idempotencyKey);

} // namespace ledger::templates::payments
