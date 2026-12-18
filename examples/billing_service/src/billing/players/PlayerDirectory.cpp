#include "billing/players/PlayerDirectory.hpp"

#include "generated/cpp/clients/AccountServiceApiPrivateClient.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <optional>
#include <string>

namespace billing
{

PlayerDirectory::PlayerDirectory(const billing_api::AccountServiceApiPrivateClient& client) noexcept : client_(client)
{
}

boxpp::ServiceResult<BillingPlayerProfile> PlayerDirectory::getProfile(const billing_api::PlayerId& player) const noexcept
{
  // TODO(billing): `OR_404(client_.getBillingProfile(…), …)` once billing's endpoints declare 502 (the folds,
  // as400Or503 among them, answer a BadGateway as 400 today); until then a failed call stays Unavailable.
  const boxpp::ServiceClientResult<std::optional<BillingPlayerProfile>> billingProfile = client_.getBillingProfile({.playerId = player});
  if (!billingProfile.ok() || !billingProfile.data)
  {
    return boxpp::ServiceResult<BillingPlayerProfile>::ofError(unavailable("account_service: " + billingProfile.error.value_or("no answer")));
  }

  if (!billingProfile.data->has_value())
  {
    return boxpp::ServiceResult<BillingPlayerProfile>::ofError(notFound("player " + std::to_string(player.value()) + " not found"));
  }

  return boxpp::ServiceResult<BillingPlayerProfile>::of(**billingProfile.data);
}

boxpp::ServiceResult<LimitCheckAnswer> PlayerDirectory::checkLimits(const LimitCheckRequest::Fields& request) const noexcept
{
  const boxpp::ServiceClientResult<LimitCheckAnswer> answered = client_.checkLimits(request, {.playerId = request.playerId});
  if (!answered.ok() || !answered.data)
  {
    return boxpp::ServiceResult<LimitCheckAnswer>::ofError(unavailable("account_service limits: " + answered.error.value_or("no answer")));
  }

  return boxpp::ServiceResult<LimitCheckAnswer>::of(*answered.data);
}

} // namespace billing
