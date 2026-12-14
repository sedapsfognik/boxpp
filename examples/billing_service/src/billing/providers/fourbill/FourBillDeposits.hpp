#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/providers/fourbill/FourBillGateway.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::fourbill
{

/// Starts a 4bill deposit with the gateway's method (today's FourBillPixPp / FourBillMercadoPagoPp
/// ::requestDeposit, Pix.cpp:29-217, MP.cpp:25-229, and FourBillPp::createDepositTransaction): checks what
/// the method needs, converts the requested amount to the provider's currency and adds the deposit fee, asks
/// 4bill for a payment page and writes DepositLinkGeneratedByPaymentProvider (amount and fee in the provider's
/// currency), or its own failure row (DepositCurrencyConversionFailed,
/// DepositLinkGenerationByPaymentProviderFailed). Where today's code throws, the failure is
/// internal(DepositPreparationFailed) and nothing is written here: the core writes its row.
Outcome<DepositStarted> requestDeposit(Billing& billing, const FourBillGateway& gateway, const DepositContext& context) noexcept;

} // namespace billing::providers::fourbill
