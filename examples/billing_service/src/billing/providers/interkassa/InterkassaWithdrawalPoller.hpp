#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::interkassa
{

// Today's withdrawal status poller (startCheckingWithdrawalStatuses, InterkassaP2PPp.cpp:1158-1673), its
// Interkassa part, as two functions. TODO(billing): never scheduled, as today: startCheckingWithdrawalStatuses
// is never called (only stop, AccountAPI.cpp:471) and its Interkassa branches are commented out (bug B13), so
// an accepted Interkassa payout stays pending. Before scheduling it (a chron job), check it against
// Interkassa's documentation: the decision on the envelope's code (bug B16), the `br` checkout for every
// call, the window of declineExpiredWithdrawals (bug B15). The Test provider's part is the Test integration's.

/// Task 1 (InterkassaP2PPp.cpp:1431-1532): for each Interkassa withdrawal whose latest row is
/// WithdrawalRequestApprovedByPaymentProvider (up to withdrawal_poll_count), GET /v1/withdraw/{id} (the id of
/// data[0] in the row's stored answer) with the `br` checkout's headers; an ok answer with code 0 records the
/// payout (WithdrawalWebhookApprovedByPaymentProvider: pending → paid), 43101 leaves it pending, any other code
/// declines it (WithdrawalRequestDeclinedByPaymentProvider: pending → available). A BillingFailure only when the
/// batch can't run; one withdrawal's failure is logged and the next is checked.
/// TODO(billing): review — changed from today: one failed withdrawal aborted the rest of the batch, and a
/// failed GET dereferenced null (a crash, bug B14); here it is logged and skipped.
std::optional<BillingFailure> checkWithdrawalStatuses(Billing& billing) noexcept;

/// Task 2 (InterkassaP2PPp.cpp:1535-1655): declines, as WithdrawalRequestApprovalPeriodExpired, each
/// Interkassa withdrawal still requested, approved by the provider or queued whose latest row was written
/// between the start of the day withdrawal_confirm_window_ms ago and the end of today (UTC).
/// TODO(billing): that window holds the recent withdrawals, the opposite of "too old" (bug B15); kept. Today
/// the rows of the window were grouped by uuid and judged by their highest type id; here by the latest row.
std::optional<BillingFailure> declineExpiredWithdrawals(Billing& billing) noexcept;

} // namespace billing::providers::interkassa
