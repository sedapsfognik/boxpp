#pragma once

#include "billing/psps/fourbill/FourBillGateway.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::psps::fourbill
{

/// Starts a 4bill deposit with the gateway's method (today's FourBillPixPp / FourBillMercadoPagoPp
/// ::requestDeposit, Pix.cpp:29-217, MP.cpp:25-229, and FourBillPp::createDepositTransaction): checks what
/// the method needs, converts the requested amount to the provider's currency and adds the deposit fee, asks
/// 4bill for a payment page and writes DepositLinkGeneratedByPaymentProvider (amount and fee in the provider's
/// currency), or its own failure row (DepositCurrencyConversionFailed,
/// DepositLinkGenerationByPaymentProviderFailed). Where today's code throws, the failure is
/// internal(DepositPreparationFailed) and nothing is written here: the core writes its row.
boxpp::ServiceResult<DepositStarted> requestDeposit(BillingService& billing, const FourBillGateway& gateway, const DepositContext& context) noexcept;

} // namespace billing::psps::fourbill
