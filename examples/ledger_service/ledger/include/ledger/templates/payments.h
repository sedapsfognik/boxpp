#pragma once

// Deposits, withdrawals, chargebacks and debt (proposal §4.1, §4.2, Appendix C §C.3).
// Idempotency key of a payment entry: "{transaction uuid}:{money-moving state}".

#include "ledger/templates/common.h"

namespace ledger::templates::payments
{

struct DepositArgs
{
  OwnerId player = 0;
  Funds funds;          // credited to the player
  std::string provider; // counterparty ref of provider_clearing
  std::string transactionUuid;
  std::optional<std::string> stateRowId;
  std::string state = "deposit_approved";
  std::optional<Funds> houseAbsorbedFee; // fee the house pays the provider (house_psp_fee_expense), in the funds' unit
};

// provider → player_receivable (repays debt first) and the rest → player_available.
Result<JournalEntrySpec> depositApprove(const Meta& meta, const DepositArgs& a);
// provider → player_deposit_hold(transaction), held for PRM review.
Result<JournalEntrySpec> depositHold(const Meta& meta, const DepositArgs& a);
// PRM approved: the whole hold → receivable (debt) / available; closes the hold. `funds` names the
// unit; its amount isn't used (the hold's balance is).
JournalEntrySpec depositHoldRelease(const Meta& meta, const DepositArgs& a);
// PRM refunded to the payer: the whole hold → provider; closes the hold (`funds` as above).
JournalEntrySpec depositHoldRefund(const Meta& meta, const DepositArgs& a);

// Every optional part is in the funds' unit; a part in another one is refused.
struct WithdrawalArgs
{
  OwnerId player = 0;
  Funds funds; // total that leaves player_pending_withdrawal
  std::string provider;
  std::string transactionUuid;
  std::optional<std::string> stateRowId;
  std::string state;
  std::optional<Funds> feeToHouse; // withdrawalPaid: part kept by the house
  std::optional<Funds> tax;        // withdrawalPaid: part withheld for a tax authority
  std::string taxCountry;          // required with a tax
  // withdrawalRequest: winnings of an old casino bonus the player gives up to withdraw (the quote
  // they confirmed), forfeited in the same entry (house_bonus_forfeit).
  std::optional<Funds> bonusForfeiture;
};

Result<JournalEntrySpec> withdrawalRequest(const Meta& meta, const WithdrawalArgs& a);
// Provider's success webhook: the money leaves the house.
Result<JournalEntrySpec> withdrawalPaid(const Meta& meta, const WithdrawalArgs& a);
// Cancel by player/PRM/risk, provider decline: back to available.
JournalEntrySpec withdrawalReturn(const Meta& meta, const WithdrawalArgs& a);
// PRM decline: still the player's money, but withheld (terminal).
JournalEntrySpec withdrawalWithhold(const Meta& meta, const WithdrawalArgs& a);

struct ChargebackArgs
{
  OwnerId player = 0;
  Funds funds;
  std::string provider;
  std::string transactionUuid;
  std::string providerStatus; // part of the idempotency key
};

// Takes back what the player still has; the rest becomes debt (player_receivable < 0).
Result<JournalEntrySpec> chargeback(const Meta& meta, const ChargebackArgs& a);
// Writes off the whole debt (house_bad_debt_expense). Requires actor and comment.
JournalEntrySpec debtWriteOff(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey);
// Confiscation from available, pending withdrawal or a withheld account, in the account's unit.
// Requires actor and comment.
Result<JournalEntrySpec> confiscate(const Meta& meta, const AccountKey& from, const Funds& funds, std::string idempotencyKey);

} // namespace ledger::templates::payments
