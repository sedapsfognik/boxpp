#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/CashierProviders.hpp"
#include "generated/cpp/types/PlayerId.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::cashier
{

/// Today's GET /public/payment_providers (requestPaymentProvidersInfo, GE:151-296; §1.5): the providers the
/// player's traffic country and the per-player lists let them see, one entry per provider and currency, with
/// the bounds the player's deposit limit leaves, the fees and the quick picks.
Outcome<CashierProviders> cashierProviders(Billing& billing, const billing_api::PlayerId& player) noexcept;

} // namespace billing::cashier
