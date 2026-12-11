#pragma once

// Payments: deposits, withdrawals, confiscation and debt (proposal §4.1, §4.2, Appendix C §C.3).
// Idempotency key of a payment entry: "{transaction uuid}:{money-moving state}". Each function builds
// the entry of the operation it is named after (deposit::approved for DepositApproved, the endpoint
// /deposit/approve).

#include "ledger/templates/common.h"

namespace ledger::templates
{

namespace deposit
{

struct Args
{
  OwnerId player = 0;
  Funds funds;          // credited to the player
  std::string provider; // counterparty ref of provider_clearing
  std::string transactionUuid;
  std::optional<std::string> stateRowId   = std::nullopt;
  std::optional<std::string> providerTxId = std::nullopt; // linked as ProviderTx when the caller knows it
  std::string state                       = "deposit_approved";
  std::optional<Funds> houseAbsorbedFee   = std::nullopt; // fee the house pays the provider (house_psp_fee_expense), in the funds' unit
};

// provider → player_debt (repays debt first) and the rest → player_available.
Result<JournalEntrySpec> approved(const Meta& meta, const Args& a) noexcept;
// provider → player_deposit_hold(transaction), held for PRM review.
Result<JournalEntrySpec> held(const Meta& meta, const Args& a) noexcept;
// PRM cleared it: the whole hold → debt, then available; closes the hold. `funds` names the unit;
// its amount isn't used (the hold's balance is).
JournalEntrySpec released(const Meta& meta, const Args& a) noexcept;
// PRM refunded it to the payer: the whole hold → provider; closes the hold (`funds` as above).
JournalEntrySpec refunded(const Meta& meta, const Args& a) noexcept;

struct ChargebackArgs
{
  OwnerId player = 0;
  Funds funds;
  std::string provider;
  std::string transactionUuid;
  std::optional<std::string> providerTxId = std::nullopt;
  std::string providerStatus; // part of the idempotency key
};

// Takes back what the player still has; the rest becomes debt (player_debt < 0).
Result<JournalEntrySpec> chargedBack(const Meta& meta, const ChargebackArgs& a) noexcept;

} // namespace deposit

namespace withdrawal
{

// Every optional part is in the funds' unit; a part in another one is refused.
struct Args
{
  OwnerId player = 0;
  Funds funds; // total that leaves player_pending_withdrawal
  std::string provider;
  std::string transactionUuid;
  std::optional<std::string> stateRowId   = std::nullopt;
  std::optional<std::string> providerTxId = std::nullopt; // linked as ProviderTx when the caller knows it
  std::string state                       = {};           // empty: withdrawal_requested
  std::optional<Funds> feeToHouse         = std::nullopt; // paid: part kept by the house
  std::optional<Funds> tax                = std::nullopt; // paid: part withheld for a tax authority
  std::string taxCountry                  = {};           // required with a tax
  // requested: winnings of an old casino bonus the player gives up to withdraw (the quote they
  // confirmed), forfeited in the same entry (house_bonus_forfeit).
  std::optional<Funds> bonusForfeiture = std::nullopt;
};

Result<JournalEntrySpec> requested(const Meta& meta, const Args& a) noexcept;
// The provider's success webhook: the money leaves the house.
Result<JournalEntrySpec> paid(const Meta& meta, const Args& a) noexcept;
// Cancel by player/PRM/risk, provider decline: back to available.
JournalEntrySpec returned(const Meta& meta, const Args& a) noexcept;
// PRM decline: still the player's money, but withheld (terminal).
JournalEntrySpec withheld(const Meta& meta, const Args& a) noexcept;

} // namespace withdrawal

namespace funds
{
// Taken from available, pending withdrawal or a withheld account, in the account's unit. Requires
// actor and comment.
Result<JournalEntrySpec> confiscated(const Meta& meta, const AccountKey& from, const Funds& funds, std::string idempotencyKey) noexcept;
} // namespace funds

namespace debt
{
// Writes off the whole debt (house_bad_debt_expense). Requires actor and comment.
JournalEntrySpec writtenOff(const Meta& meta, OwnerId player, Unit unit, std::string idempotencyKey) noexcept;
} // namespace debt

} // namespace ledger::templates
