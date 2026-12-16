#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

#include <string_view>

namespace billing::psps::gumballpay
{

// GumBallPay's saved cards: a card is known by its mask, the first six and last four digits joined by '+'.

/// The mask of a 16-digit card number (`123456+7890`); std::nullopt for any other length, as today
/// (GumBallPayPp.cpp:173-176). Only the mask leaves this function: the number is never stored or logged.
std::optional<std::string> cardMaskOf(std::string_view cardNumber) noexcept;

/// The card reference sent as `cardrefid`: the verification id of the player's first KYC card with that
/// mask, std::nullopt when there is none (today's getGumBallPayCardRefId, GumBallPayPp.cpp:488-509).
/// TODO(billing): card_masks.card_ref_id was dropped (V1.327); today's code sends KYC's verification id
/// instead, which is likely not a Paynet card reference (bug #6, its own TODO at :490); kept.
boxpp::ServiceResult<std::optional<std::string>> cardRefId(BillingTx& tx, const billing_api::PlayerId& player, const std::string& mask) noexcept;

/// Whether the player has a KYC card with that mask (the poller only logs when not, GumBallPayPp.cpp:694-707).
boxpp::ServiceResult<bool> hasKycCard(BillingTx& tx, const billing_api::PlayerId& player, const std::string& mask) noexcept;

} // namespace billing::psps::gumballpay
