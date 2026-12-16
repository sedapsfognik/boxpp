#include "billing/players/PlayerDirectory.hpp"

#include "billing/core/ServiceErrors.hpp"
#include "generated/cpp/clients/AccountServiceApiPrivateClient.hpp"

#include <string>

namespace billing
{

PlayerDirectory::PlayerDirectory(const billing_api::AccountServiceApiPrivateClient& client) noexcept : client_(client)
{
}

boxpp::ServiceResult<BillingPlayerProfile> PlayerDirectory::profile(const billing_api::PlayerId& player) const noexcept
{
  const boxpp::ClientResult<BillingPlayerProfile> answered = client_.getBillingProfile({.player_id = player});
  if (answered.statusCode == 404)
  {
    return boxpp::ServiceResult<BillingPlayerProfile>::ofError(notFound("player " + std::to_string(player.value()) + " not found"));
  }

  if (!answered.ok() || !answered.data)
  {
    return boxpp::ServiceResult<BillingPlayerProfile>::ofError(unavailable("account_service: " + answered.error.value_or("no answer")));
  }

  return boxpp::ServiceResult<BillingPlayerProfile>::of(*answered.data);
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
