#pragma once

#include "generated/cpp/clients/PayplaceApiApiClient.hpp"
#include "generated/cpp/models/providers/PayplaceCredentials.hpp"
#include "generated/cpp/models/providers/PayplaceSettings.hpp"

#include <memory>

#include <boxpp/client/HttpTransport.hpp>

namespace billing::providers::payplace
{

/// A Payplace client for one commerce account: its own HeaderTransport over the shared transport, adding
/// HTTP Basic auth (account id, auth API key) to every call (today's prepareBasicAuth, PayplacePp.cpp:1663-1674:
/// timeout 10 s). One per credential set: payin and payout, IBAN and card.
std::shared_ptr<billing_api::PayplaceApiApiClient>
clientFor(const std::shared_ptr<boxpp::HttpTransport>& shared, const PayplaceSettings& settings, const PayplaceCredentials& account) noexcept;

} // namespace billing::providers::payplace
