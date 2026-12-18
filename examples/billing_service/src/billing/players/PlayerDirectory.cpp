#include "billing/players/PlayerDirectory.hpp"

#include "generated/cpp/clients/AccountServiceApiPrivateClient.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <string>

namespace billing
{

PlayerDirectory::PlayerDirectory(const billing_api::AccountServiceApiPrivateClient& client) noexcept : client_(client)
{
}

boxpp::ServiceResult<BillingPlayerProfile> PlayerDirectory::getProfile(const billing_api::PlayerId& player) const noexcept
{
  const boxpp::ClientResult<BillingPlayerProfile> billingProfile = client_.getBillingProfile({.player_id = player});
  if (billingProfile.statusCode == 404)
  {
    return boxpp::ServiceResult<BillingPlayerProfile>::ofError(notFound("player " + std::to_string(player.value()) + " not found"));
  }

  if (!billingProfile.ok() || !billingProfile.data)
  {
    return boxpp::ServiceResult<BillingPlayerProfile>::ofError(unavailable("account_service: " + billingProfile.error.value_or("no answer")));
  }

  return boxpp::ServiceResult<BillingPlayerProfile>::of(*billingProfile.data);
}

boxpp::ServiceResult<LimitCheckAnswer> PlayerDirectory::checkLimits(const LimitCheckRequest::Fields& request) const noexcept
{
  const boxpp::ClientResult<LimitCheckAnswer> answered = client_.checkLimits(request, {.player_id = request.player_id});
  if (!answered.ok() || !answered.data)
  {
    return boxpp::ServiceResult<LimitCheckAnswer>::ofError(unavailable("account_service limits: " + answered.error.value_or("no answer")));
  }

  return boxpp::ServiceResult<LimitCheckAnswer>::of(*answered.data);
}

} // namespace billing
