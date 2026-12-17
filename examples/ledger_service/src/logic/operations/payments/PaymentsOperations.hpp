#pragma once

// Payments: deposits, withdrawals, confiscation and debt (proposal §4.1, §4.2, Appendix C §C.3).
// Idempotency key of a payment entry: "{transaction uuid}:{operation}". Each function builds
// the entry of the operation it is named after from that operation's validated request
// (deposit::approved takes DepositApproved, the endpoint /deposit/approve). The reason is the
// request's when it has one, else the operation's own; actor and comment are the request's. A
// provider's clearing account is named by the provider and the transaction's shard ("Skrill:12").
// Each function lives in the file
// named after its operation (src/logic/operations/payments/DepositApproved.cpp); what they share is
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
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Result.hpp"

#include <optional>

namespace ledger::operations
{

namespace deposit
{

} // namespace deposit

namespace withdrawal
{

} // namespace withdrawal

namespace funds
{
} // namespace funds

namespace debt
{
} // namespace debt

} // namespace ledger::operations
