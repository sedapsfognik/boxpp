#pragma once

#include "billing/app/Billing.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

class BillingService;

namespace billing_service
{

// The one Billing of the process (src/Lifecycle.cpp starts and stops it).

/// Keeps billing's settings until start (main() reads config/billing.json before the service starts).
void configure(const BillingSettings& settings) noexcept;

/// Builds Billing on the service's `billing` pool. False when configure() wasn't called.
bool startBilling(BillingService& service) noexcept;

void stopBilling() noexcept;

/// The running Billing. Called only by handlers, which run between start and stop (boxpp::fatal otherwise).
billing::Billing& app() noexcept;

} // namespace billing_service
