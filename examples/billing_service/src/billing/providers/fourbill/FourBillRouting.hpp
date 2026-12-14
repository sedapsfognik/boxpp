#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/providers/fourbill/FourBillGateway.hpp"
#include "generated/cpp/enums/PspId.hpp"

#include <memory>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::fourbill
{

// Which 4bill method a payment is (today's FourBillFactory, Factory.cpp:8-21: 13 is Pix, 17 Mercado Pago).

/// The gateway of a 4bill method; nullptr when billing has no 4bill settings (or `method` isn't 4bill's).
std::shared_ptr<FourBillGateway> gatewayOf(const Billing& billing, billing_api::PspId method) noexcept;

/// The gateway of the method a stored payment was made with, for its webhooks: another provider is today's
/// 400 "can't handle payment provider: <name>"; no 4bill settings is Internal.
Outcome<std::shared_ptr<FourBillGateway>> gatewayForPayment(const Billing& billing, billing_api::PspId provider) noexcept;

} // namespace billing::providers::fourbill
