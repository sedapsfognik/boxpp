#pragma once

// Payments: deposits, withdrawals, confiscation and debt (proposal §4.1, §4.2, Appendix C §C.3).
// Idempotency key of a payment entry: "{transaction uuid}:{money-moving state}". Each function builds
// the entry of the operation it is named after from that operation's validated request
// (deposit::approved takes DepositApproved, the endpoint /deposit/approve); a request missing a
// nested model it needs (its funds, its money config) is refused (Invalid). A provider's clearing
// account is named by the provider ("Skrill").

#include "DebtWrittenOff.hpp"
#include "DepositApproved.hpp"
#include "DepositChargedBack.hpp"
#include "DepositHeld.hpp"
#include "DepositRefunded.hpp"
#include "DepositReleased.hpp"
#include "FundsConfiscated.hpp"
#include "WithdrawalPaid.hpp"
#include "WithdrawalRequested.hpp"
#include "WithdrawalReturned.hpp"
#include "WithdrawalWithheld.hpp"
#include "ledger/templates/common.h"

#include <optional>
#include <string>

namespace ledger::templates
{

namespace deposit
{

// What a deposit entry can carry that no request does: the platform's state row (linked as
// PaymentTransactionState), the money-moving state of the key when it isn't the operation's own
// (empty: deposit_approved, deposit_held, deposit_released, deposit_refunded), and the fee the house
// pays the provider (approved only: house_psp_fee_expense, in the funds' unit).
struct Extras
{
  std::optional<std::string> stateRowId = std::nullopt;
  std::string state                     = {};
  std::optional<Funds> houseAbsorbedFee = std::nullopt;
};

// provider → player_debt (repays debt first) and the rest → player_available.
Result<JournalEntrySpec> approved(const Meta& meta, const DepositApproved& request, const Extras& extras = {}) noexcept;
// provider → player_deposit_hold(transaction), held for PRM review.
Result<JournalEntrySpec> held(const Meta& meta, const DepositHeld& request, const Extras& extras = {}) noexcept;
// PRM cleared it: the whole hold → debt, then available; closes the hold. The request's money config
// names the unit (the hold's balance is the amount).
Result<JournalEntrySpec> released(const Meta& meta, const DepositReleased& request, const Extras& extras = {}) noexcept;
// PRM refunded it to the payer: the whole hold → provider; closes the hold (the unit as above).
Result<JournalEntrySpec> refunded(const Meta& meta, const DepositRefunded& request, const Extras& extras = {}) noexcept;

// Takes back what the player still has; the rest becomes debt (player_debt < 0). The provider's
// status is part of the idempotency key.
Result<JournalEntrySpec> chargedBack(const Meta& meta, const DepositChargedBack& request) noexcept;

} // namespace deposit

namespace withdrawal
{

// What a withdrawal entry can carry that no request does: the platform's state row (linked as
// PaymentTransactionState), the money-moving state of the key when it isn't the operation's own
// (empty: withdrawal_requested, withdrawal_paid, ...), and (paid only) the part withheld for a tax
// authority, in the funds' unit (another one is refused), with its country (required with a tax).
struct Extras
{
  std::optional<std::string> stateRowId = std::nullopt;
  std::string state                     = {};
  std::optional<Funds> tax              = std::nullopt;
  std::string taxCountry                = {};
};

// available → player_pending_withdrawal. `bonus_forfeiture` (the winnings of an old casino bonus the
// player gives up to withdraw, the quote they confirmed) is forfeited in the same entry
// (house_bonus_forfeit), in the funds' unit (another one is refused).
Result<JournalEntrySpec> requested(const Meta& meta, const WithdrawalRequested& request, const Extras& extras = {}) noexcept;
// The provider's success webhook: the money leaves the house. `fee_to_house` is kept by the house,
// in the funds' unit (another one is refused).
Result<JournalEntrySpec> paid(const Meta& meta, const WithdrawalPaid& request, const Extras& extras = {}) noexcept;
// Cancel by player/PRM/risk, provider decline: back to available.
Result<JournalEntrySpec> returned(const Meta& meta, const WithdrawalReturned& request, const Extras& extras = {}) noexcept;
// PRM decline: still the player's money, but withheld (terminal).
Result<JournalEntrySpec> withheld(const Meta& meta, const WithdrawalWithheld& request, const Extras& extras = {}) noexcept;

} // namespace withdrawal

namespace funds
{
// Taken from available, pending withdrawal or a withheld account (named by `transaction_id`, refused
// without one), in the account's unit. Requires actor and comment.
Result<JournalEntrySpec> confiscated(const Meta& meta, const FundsConfiscated& request) noexcept;
} // namespace funds

namespace debt
{
// Writes off the whole debt in the request's money config (house_bad_debt_expense). Requires actor
// and comment.
Result<JournalEntrySpec> writtenOff(const Meta& meta, const DebtWrittenOff& request) noexcept;
} // namespace debt

} // namespace ledger::templates
