#pragma once

#include "generated/cpp/types/Url.hpp"

#include <chrono>

#include <settings/ClientSettings.hpp>

namespace billing
{

/// The settings a provider's generated client is built from (`XxxApiApiClient(transport, settings)`):
/// the provider's address from its own settings block and the call's timeout, no key (each provider
/// signs or authenticates its calls in its own transport, src/billing/psps/). A Url is never refused
/// as a base_url, so neither is the result.
ClientSettings providerClientSettings(const billing_api::Url& baseUrl, std::chrono::milliseconds timeout) noexcept;

} // namespace billing
