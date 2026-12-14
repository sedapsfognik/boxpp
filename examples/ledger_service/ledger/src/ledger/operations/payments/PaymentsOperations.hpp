#pragma once

// Payments: deposits, withdrawals, confiscation and debt (proposal §4.1, §4.2, Appendix C §C.3).
// Idempotency key of a payment entry: "{transaction uuid}:{operation}". Each function builds
// the entry of the operation it is named after from that operation's validated request
// (deposit::approved takes DepositApproved, the endpoint /deposit/approve). The reason is the
// request's when it has one, else the operation's own; actor and comment are the request's. A
// provider's clearing account is named by the provider and the transaction's shard ("Skrill:12",
// payments/PaymentClearing.hpp). Each function lives in the file
// named after its operation (ledger/src/ledger/operations/payments/DepositApproved.cpp); what they share is
// in the other files of payments/ (PaymentKeys.hpp, PaymentLinks.hpp, DebtRepayment.hpp, …).
// Every payment links its transaction, and the request's provider transaction and platform state
// row (PaymentTransactionState) when it carries them.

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
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/Result.hpp"

#include <optional>

namespace ledger::operations
{

namespace deposit
{

// provider → player_debt (repays debt first) and the rest → player_available (DepositApproveByPp).
// The request's `house_absorbed_fee` (house_psp_fee_expense → provider) is in the funds' money config.
Result<JournalEntrySpec> approved(const DepositApproved& request) noexcept;
// provider → player_deposit_hold(transaction), held for PRM review (DepositHeld).
Result<JournalEntrySpec> held(const DepositHeld& request) noexcept;
// PRM cleared it: the whole hold → debt, then available; closes the hold (DepositReleased). The
// hold is in the request's money config (its balance is the amount).
Result<JournalEntrySpec> released(const DepositReleased& request) noexcept;
// PRM refunded it to the payer: the whole hold → provider; closes the hold (the money config as above; the
// request's reason).
Result<JournalEntrySpec> refunded(const DepositRefunded& request) noexcept;

// Takes back what the player still has; the rest becomes debt (player_debt < 0). The provider's
// status is part of the idempotency key (DepositChargedBack).
Result<JournalEntrySpec> chargedBack(const DepositChargedBack& request) noexcept;

} // namespace deposit

namespace withdrawal
{

// available → player_pending_withdrawal (WithdrawalRequestByPlayer). `bonus_forfeiture` (the winnings
// of an old casino bonus the player gives up to withdraw, the quote they confirmed) is forfeited in
// the same entry (house_bonus_forfeit), in the funds' money config (another one is refused).
Result<JournalEntrySpec> requested(const WithdrawalRequested& request) noexcept;
// The provider's success webhook: the money leaves the house (WithdrawalApproveByPp). `fee_to_house`
// is kept by the house, `tax` goes to `tax_country`'s tax_payable, both in the funds' money config
// (another one is refused); a tax needs its country.
Result<JournalEntrySpec> paid(const WithdrawalPaid& request) noexcept;
// Cancel by player/PRM/risk, provider decline: back to available (the request's reason).
Result<JournalEntrySpec> returned(const WithdrawalReturned& request) noexcept;
// PRM decline: still the player's money, but withheld (terminal; the request's reason).
Result<JournalEntrySpec> withheld(const WithdrawalWithheld& request) noexcept;

} // namespace withdrawal

namespace funds
{
// Taken from available, pending withdrawal or a withheld account (named by `transaction_id`, refused
// without one), in the funds' money config (FundsConfiscated, with the request's actor and comment).
Result<JournalEntrySpec> confiscated(const FundsConfiscated& request) noexcept;
} // namespace funds

namespace debt
{
// Writes off the whole debt in the request's money config (house_bad_debt_expense; DebtWrittenOff,
// with the request's actor and comment).
Result<JournalEntrySpec> writtenOff(const DebtWrittenOff& request) noexcept;
} // namespace debt

} // namespace ledger::operations
