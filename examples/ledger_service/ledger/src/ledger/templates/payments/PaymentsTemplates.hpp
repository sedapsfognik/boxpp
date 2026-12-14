#pragma once

// Payments: deposits, withdrawals, confiscation and debt (proposal §4.1, §4.2, Appendix C §C.3).
// Idempotency key of a payment entry: "{transaction uuid}:{money-moving state}". Each function builds
// the entry of the operation it is named after from that operation's validated request
// (deposit::approved takes DepositApproved, the endpoint /deposit/approve). The reason is the
// request's when it has one, else the operation's own; actor and comment are the request's. A
// provider's clearing account is named by the provider ("Skrill"). Each function lives in the file
// named after its operation (ledger/src/ledger/templates/payments/DepositApproved.cpp); what they share is
// in the other files of payments/ (PaymentKeys.hpp, PaymentLinks.hpp, DebtRepayment.hpp, …).
//
// What an entry can carry that no request does comes as the operation's extras (DepositExtras,
// WithdrawalExtras, protocol/spec/models/core): the platform's state row (linked as
// PaymentTransactionState), the money-moving state of the key when it isn't the operation's own
// (absent: deposit_approved, deposit_held, ..., withdrawal_requested, withdrawal_paid, ...), the fee
// the house pays the provider (deposit approved only) and the tax withheld (withdrawal paid only).

#include "DebtWrittenOff.hpp"
#include "DepositApproved.hpp"
#include "DepositChargedBack.hpp"
#include "DepositExtras.hpp"
#include "DepositHeld.hpp"
#include "DepositRefunded.hpp"
#include "DepositReleased.hpp"
#include "FundsConfiscated.hpp"
#include "WithdrawalExtras.hpp"
#include "WithdrawalPaid.hpp"
#include "WithdrawalRequested.hpp"
#include "WithdrawalReturned.hpp"
#include "WithdrawalWithheld.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/Result.hpp"

#include <optional>

namespace ledger::templates
{

namespace deposit
{

// provider → player_debt (repays debt first) and the rest → player_available (DepositApproveByPp).
// The fee the house absorbs (house_psp_fee_expense → provider) is in the funds' money config.
Result<JournalEntrySpec> approved(const DepositApproved& request, const std::optional<DepositExtras>& extras = std::nullopt) noexcept;
// provider → player_deposit_hold(transaction), held for PRM review (DepositHeld).
Result<JournalEntrySpec> held(const DepositHeld& request, const std::optional<DepositExtras>& extras = std::nullopt) noexcept;
// PRM cleared it: the whole hold → debt, then available; closes the hold (DepositReleased). The
// hold is in the request's money config (its balance is the amount).
Result<JournalEntrySpec> released(const DepositReleased& request, const std::optional<DepositExtras>& extras = std::nullopt) noexcept;
// PRM refunded it to the payer: the whole hold → provider; closes the hold (the money config as above; the
// request's reason).
Result<JournalEntrySpec> refunded(const DepositRefunded& request, const std::optional<DepositExtras>& extras = std::nullopt) noexcept;

// Takes back what the player still has; the rest becomes debt (player_debt < 0). The provider's
// status is part of the idempotency key (DepositChargedBack).
Result<JournalEntrySpec> chargedBack(const DepositChargedBack& request) noexcept;

} // namespace deposit

namespace withdrawal
{

// available → player_pending_withdrawal (WithdrawalRequestByPlayer). `bonus_forfeiture` (the winnings
// of an old casino bonus the player gives up to withdraw, the quote they confirmed) is forfeited in
// the same entry (house_bonus_forfeit), in the funds' money config (another one is refused).
Result<JournalEntrySpec> requested(const WithdrawalRequested& request, const std::optional<WithdrawalExtras>& extras = std::nullopt) noexcept;
// The provider's success webhook: the money leaves the house (WithdrawalApproveByPp). `fee_to_house`
// is kept by the house, the extras' tax goes to its country's tax_payable, both in the funds' money config
// (another one is refused); a tax needs its country.
Result<JournalEntrySpec> paid(const WithdrawalPaid& request, const std::optional<WithdrawalExtras>& extras = std::nullopt) noexcept;
// Cancel by player/PRM/risk, provider decline: back to available (the request's reason).
Result<JournalEntrySpec> returned(const WithdrawalReturned& request, const std::optional<WithdrawalExtras>& extras = std::nullopt) noexcept;
// PRM decline: still the player's money, but withheld (terminal; the request's reason).
Result<JournalEntrySpec> withheld(const WithdrawalWithheld& request, const std::optional<WithdrawalExtras>& extras = std::nullopt) noexcept;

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

} // namespace ledger::templates
