#pragma once

#include "generated/cpp/models/providers/InterkassaPayoutDecision.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawAnswer.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawalList.hpp"

#include <optional>
#include <string>

namespace billing::providers::interkassa
{

/// Today's decision after a payout (InterkassaP2PPp.cpp:563-607), from the POST's answer (or why it failed)
/// and the GET by paymentNo that always follows it (or none when it failed):
/// - the GET failed or isn't ok: declined, "<the POST's answer>\n<why the POST failed>";
/// - the POST isn't ok: declined, "<the POST's answer>\nwithdrawal request status is not \"ok\": \n<the POST's answer>";
/// - both ok: accepted, the GET's answer.
/// TODO(billing): review — changed from today: when the POST failed outright today's code dereferenced its
/// missing answer (a crash, bug B1); here its answer is empty in the first text and the second declines with
/// the failure's text.
/// TODO(billing): a POST that isn't ok while the GET by paymentNo is may mean Interkassa has the payout: it
/// is declined and the money returned all the same, a possible double payout (bug B2); kept.
InterkassaPayoutDecision payoutDecision(const std::optional<InterkassaWithdrawAnswer>& posted,
                                        const std::string& postFailure,
                                        const std::optional<InterkassaWithdrawalList>& found) noexcept;

} // namespace billing::providers::interkassa
