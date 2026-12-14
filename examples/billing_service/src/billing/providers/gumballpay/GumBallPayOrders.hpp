#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/providers/GumBallPaySettings.hpp"

#include <map>
#include <string>

#include <boxpp/types/Uuid.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::gumballpay
{

// The Paynet calls about an existing order: login, client_orderid (our uuid), orderid (paynet-order-id) and
// their control (GumBallPayOrderRequest).

/// The order's status answer, its fields as Paynet sent them (today's getGumBallPayTransactionById,
/// GumBallPayPp.cpp:296-345, used only by the poller). Any status but 200 is DepositPreparationFailed.
Outcome<std::map<std::string, std::string>>
orderStatus(const Billing& billing, const GumBallPaySettings& settings, const boxpp::Uuid& clientOrderId, const std::string& orderId) noexcept;

/// A card reference for the order's card (today's requestGumBallPayCardRefId, GumBallPayPp.cpp:430-486).
/// TODO(billing): never called today; kept, uncalled. Today a non-numeric error-code made it throw a
/// bad_lexical_cast (bug #22); here every refusal is DepositPreparationFailed.
Outcome<std::string>
createCardRef(const Billing& billing, const GumBallPaySettings& settings, const boxpp::Uuid& clientOrderId, const std::string& orderId) noexcept;

} // namespace billing::providers::gumballpay
