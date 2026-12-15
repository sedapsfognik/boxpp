#pragma once

#include "generated/cpp/types/Url.hpp"

#include <chrono>

#include <settings/ClientSettings.hpp>

namespace billing
{

/// The settings a PSP's generated client is built from (`XxxApiApiClient(transport, settings)`): the
/// PSP's address from its own settings block and the call's timeout, no key (each PSP signs or
/// authenticates its calls in its own transport, src/billing/psps/). A Url is never refused
/// as a base_url, so neither is the result.
ClientSettings pspClientSettings(const billing_api::Url& baseUrl, std::chrono::milliseconds timeout) noexcept;

} // namespace billing
