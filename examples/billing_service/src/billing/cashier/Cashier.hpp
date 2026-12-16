#pragma once

#include "generated/cpp/models/CashierPsps.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::cashier
{

/// Today's GET /public/psps (requestPspsInfo, GE:151-296; §1.5): the providers the
/// player's traffic country and the per-player lists let them see, one entry per provider and currency, with
/// the bounds the player's deposit limit leaves, the fees and the quick picks.
boxpp::ServiceResult<CashierPsps> cashierPsps(BillingService& billing, const billing_api::PlayerId& player) noexcept;

} // namespace billing::cashier
