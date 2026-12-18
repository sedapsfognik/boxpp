#include "psps/interkassa/InterkassaPayoutDecision.hpp"

#include "generated/cpp/enums/InterkassaApiStatus.hpp"
#include "generated/cpp/enums/InterkassaApiStatusConversions.hpp"
#include "generated/cpp/models/psps/InterkassaPayoutDecisionValidator.hpp"
#include "generated/cpp/models/psps/InterkassaWithdrawAnswerValidator.hpp"
#include "generated/cpp/models/psps/InterkassaWithdrawalListValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"

namespace billing::psps::interkassa
{

namespace
{

bool isOk(const std::optional<std::string>& status) noexcept
{
  return status.has_value() && *status == billing_api::toStringStd(billing_api::InterkassaApiStatus::Ok);
}

InterkassaPayoutDecision decided(bool accepted, const std::string& text) noexcept
{
  return expectValid(InterkassaPayoutDecisionValidator::create({
                       .accepted = accepted,
                       .text     = text,
                     }),
                     "InterkassaPayoutDecision");
}

} // namespace

InterkassaPayoutDecision getPayoutDecision(const std::optional<InterkassaWithdrawAnswer>& posted,
                                           const std::string& postFailure,
                                           const std::optional<InterkassaWithdrawalList>& found) noexcept
{
  const std::string postedJson = posted ? getJson<InterkassaWithdrawAnswer, InterkassaWithdrawAnswerValidator>(*posted) : "";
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

  return decided(true, getJson<InterkassaWithdrawalList, InterkassaWithdrawalListValidator>(*found));
}

} // namespace billing::psps::interkassa
