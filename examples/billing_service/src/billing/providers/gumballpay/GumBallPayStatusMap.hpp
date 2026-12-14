#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

#include <optional>

#include <string_view>

namespace billing::providers::gumballpay
{

/// The row an order's Paynet status writes (the poller's branches, GumBallPayPp.cpp:625-763): approved →
/// DepositWebhookApprovedByPaymentProvider; declined, error and filtered → DepositWebhookDeclinedByPaymentProvider;
/// anything else (processing, unknown, a new value) → std::nullopt, asked again on the next poll.
std::optional<billing_api::TransactionType> transactionTypeOf(std::string_view status) noexcept;

} // namespace billing::providers::gumballpay
