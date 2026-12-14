#pragma once

#include <memory>

namespace billing
{
class Billing;
} // namespace billing

namespace billing_api
{
class InterkassaApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::providers::interkassa
{

/// The withdraw API's client (protocol/spec/clients/InterkassaApi.yaml) on withdrawal_api_address, through the
/// shared transport (its headers depend on the player's country, so each call passes them); nullptr when
/// Interkassa is not configured.
std::shared_ptr<billing_api::InterkassaApiApiClient> withdrawApiClient(Billing& billing) noexcept;

} // namespace billing::providers::interkassa
