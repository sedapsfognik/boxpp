#include "billing/providers/interkassa/InterkassaPayoutDecision.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/ModelJson.hpp"
#include "generated/cpp/enums/InterkassaApiStatus.hpp"
#include "generated/cpp/enums/InterkassaApiStatusConversions.hpp"
#include "generated/cpp/models/providers/InterkassaPayoutDecisionValidator.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawAnswerValidator.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawalListValidator.hpp"

namespace billing::providers::interkassa
{

namespace
{

bool isOk(const std::optional<std::string>& status) noexcept
{
  return status.has_value() && *status == billing_api::toStringStd(billing_api::InterkassaApiStatus::Ok);
}

InterkassaPayoutDecision decided(bool accepted, const std::string& text) noexcept
{
  return expectValid(InterkassaPayoutDecisionValidator::create(InterkassaPayoutDecision::Fields{
                       .accepted = accepted,
                       .text     = text,
                     }),
                     "InterkassaPayoutDecision");
}

} // namespace

InterkassaPayoutDecision payoutDecision(const std::optional<InterkassaWithdrawAnswer>& posted,
                                        const std::string& postFailure,
                                        const std::optional<InterkassaWithdrawalList>& found) noexcept
{
  const std::string postedJson = posted ? jsonOf<InterkassaWithdrawAnswer, InterkassaWithdrawAnswerValidator>(*posted) : "";
  if (!found || !isOk(found->status()))
  {
    return decided(false, postedJson + "\n" + postFailure);
  }
  if (!posted)
  {
    return decided(false, "\nwithdrawal request status is not \"ok\": \n" + postFailure);
  }
  if (!isOk(posted->status()))
  {
    return decided(false, postedJson + "\nwithdrawal request status is not \"ok\": \n" + postedJson);
  }
  return decided(true, jsonOf<InterkassaWithdrawalList, InterkassaWithdrawalListValidator>(*found));
}

} // namespace billing::providers::interkassa
