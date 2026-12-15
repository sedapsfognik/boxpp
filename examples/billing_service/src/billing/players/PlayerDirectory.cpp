#include "billing/players/PlayerDirectory.hpp"

#include "billing/core/Failures.hpp"
#include "generated/cpp/clients/AccountServiceApiPrivateClient.hpp"

#include <string>
#include <utility>

namespace billing
{

PlayerDirectory::PlayerDirectory(std::shared_ptr<billing_api::AccountServiceApiPrivateClient> client) noexcept : client_(std::move(client))
{
}

boxpp::Outcome<BillingPlayerProfile> PlayerDirectory::profile(const billing_api::PlayerId& player) const noexcept
{
  if (!client_)
  {
    return boxpp::Outcome<BillingPlayerProfile>::fail(unavailable("no account_service client"));
  }
  const boxpp::ClientResult<BillingPlayerProfile> answered = client_->getBillingProfile({.player_id = player});
  if (answered.statusCode == 404)
  {
    return boxpp::Outcome<BillingPlayerProfile>::fail(notFound("player " + std::to_string(player.value()) + " not found"));
  }
  if (!answered.ok() || !answered.data)
  {
    return boxpp::Outcome<BillingPlayerProfile>::fail(unavailable("account_service: " + answered.error.value_or("no answer")));
  }
  return boxpp::Outcome<BillingPlayerProfile>::of(*answered.data);
}

boxpp::Outcome<LimitCheckAnswer> PlayerDirectory::checkLimits(const LimitCheckRequest::Fields& request) const noexcept
{
  if (!client_)
  {
    return boxpp::Outcome<LimitCheckAnswer>::fail(unavailable("no account_service client"));
  }
  const boxpp::ClientResult<LimitCheckAnswer> answered = client_->checkLimits(request, {.player_id = request.player_id});
  if (!answered.ok() || !answered.data)
  {
    return boxpp::Outcome<LimitCheckAnswer>::fail(unavailable("account_service limits: " + answered.error.value_or("no answer")));
  }
  return boxpp::Outcome<LimitCheckAnswer>::of(*answered.data);
}

} // namespace billing
