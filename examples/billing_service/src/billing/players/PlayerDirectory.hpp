#pragma once

#include "generated/cpp/models/account/BillingPlayerProfile.hpp"
#include "generated/cpp/models/account/LimitCheckAnswer.hpp"
#include "generated/cpp/models/account/LimitCheckRequest.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <boxpp/service/ServiceResult.hpp>

namespace billing_api
{
class AccountServiceApiPrivateClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing
{

/// What billing knows about players: account_service's, through the client generated from
/// protocol/spec/clients/AccountServiceApi.yaml. Today's code reads these straight from
/// account_service's tables. TODO(account_service): the endpoints don't exist yet (docs/HANDOVER.md D6).
class PlayerDirectory
{
public:
  /// The service's `account_service` client, which outlives it.
  explicit PlayerDirectory(const billing_api::AccountServiceApiPrivateClient& client) noexcept;

  /// The player's e-mail, language, traffic country, KYC data and limits. NotFound for an unknown
  /// player; Unavailable when account_service doesn't answer.
  boxpp::ServiceResult<BillingPlayerProfile> getProfile(const billing_api::PlayerId& player) const noexcept;

  /// The player-side limits of a payment: Ludoman and the player's own limits (account_service's part
  /// of today's checkLimits).
  boxpp::ServiceResult<LimitCheckAnswer> checkLimits(const LimitCheckRequest::Fields& request) const noexcept;

private:
  const billing_api::AccountServiceApiPrivateClient& client_;
};

} // namespace billing
