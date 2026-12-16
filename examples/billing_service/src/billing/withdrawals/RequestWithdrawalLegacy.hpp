#pragma once

#include "generated/cpp/models/WithdrawalsStarted.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestV1.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::withdrawals
{

/// The legacy request (today's requestWithdrawalByPlayer, WithdrawalAPI.cpp:415-624): the money goes back
/// to the player's mandatory methods first (MandatoryMethods), the rest to `withdrawal_method_id`; methods
/// with the same account are merged; each is checked against the limits (no requisite), a refusal recorded
/// and answered 400; then one withdrawal per method. Its bugs are kept (see the TODOs). `player` is the
/// path's (the authenticated player).
boxpp::ServiceResult<WithdrawalsStarted>
requestWithdrawalLegacy(const BillingService& billing, const billing_api::PlayerId& player, const WithdrawalRequestV1& request) noexcept;

} // namespace billing::withdrawals
