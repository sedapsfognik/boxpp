#pragma once

#include "generated/cpp/models/psps/GumBallPaySettings.hpp"

#include <map>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

class BillingService;

namespace billing::psps::gumballpay
{

// The Paynet calls about an existing order: login, client_orderid (our uuid), orderid (paynet-order-id) and
// their control (GumBallPayOrderRequest).

/// The order's status answer, its fields as Paynet sent them (today's getGumBallPayTransactionById,
/// GumBallPayPp.cpp:296-345, used only by the poller). Any status but 200 is DepositPreparationFailed.
boxpp::ServiceResult<std::map<std::string, std::string>>
getOrderStatus(const BillingService& billing, const GumBallPaySettings& settings, const boxpp::Uuid& clientOrderId, const std::string& orderId) noexcept;

/// A card reference for the order's card (today's requestGumBallPayCardRefId, GumBallPayPp.cpp:430-486).
/// TODO(billing): never called today; kept, uncalled. Today a non-numeric error-code made it throw a
/// bad_lexical_cast (bug #22); here every refusal is DepositPreparationFailed.
boxpp::ServiceResult<std::string>
createCardRef(const BillingService& billing, const GumBallPaySettings& settings, const boxpp::Uuid& clientOrderId, const std::string& orderId) noexcept;

} // namespace billing::psps::gumballpay
