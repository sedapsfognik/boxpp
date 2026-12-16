#pragma once

#include "generated/cpp/models/WithdrawalStarted.hpp"
#include "generated/cpp/models/requests/WithdrawalRequest.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::withdrawals
{

/// The player asks to withdraw (today's requestWithdrawalByPlayerV2, WithdrawalAPI.cpp:626-825): a saved
/// payment method may stand for the card or IBAN; Internal needs a card, PayplaceIban an IBAN; the limits
/// (WithdrawalLimits) on the ledger's available balance; a refused request is recorded under its own uuid
/// and answered 400 with the limit's code; an accepted one is the WithdrawalRequestedByPlayer row with its
/// hold (settleRequest when the ledger refuses it). `player` is the path's (the authenticated player).
boxpp::ServiceResult<WithdrawalStarted>
requestWithdrawal(const BillingService& billing, const billing_api::PlayerId& player, const WithdrawalRequest& request) noexcept;

} // namespace billing::withdrawals
