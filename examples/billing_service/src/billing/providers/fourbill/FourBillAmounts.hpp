#pragma once

#include "generated/cpp/models/storage/PaymentProviderData.hpp"

#include <cstdint>
#include <optional>

namespace billing::providers::fourbill
{

// 4bill's money, in integer minor units both ways (no decimal text): what a deposit and a payout ask for,
// and what a paid deposit credits. Each is std::nullopt when the result would overflow.

/// The fee a deposit adds to the converted amount: the provider's deposit fee, grossed up and rounded up,
/// ceil(x / (1 − ratio) − x) (Pix.cpp:100, BasePp.cpp:61-67).
std::int64_t depositFee(const PaymentProviderData& provider, std::int64_t convertedCents) noexcept;

/// What a deposit asks 4bill for: the converted amount plus its fee (Pix.cpp:101-102).
std::optional<std::int64_t> depositTotal(std::int64_t convertedCents, std::int64_t feeCents) noexcept;

/// The fee taken from a payout. TODO(billing): computed as a deposit's (bug 1: isDeposit=true): the deposit
/// ratio and the gross-up formula, so Mercado Pago takes 7% grossed up instead of its 3.5% withdrawal fee,
/// and Pix the right ratio by coincidence with the wrong formula; kept. Today: Pix.cpp:318, MP.cpp:329.
std::int64_t payoutFee(const PaymentProviderData& provider, std::int64_t convertedCents) noexcept;

/// What a payout sends: the converted amount less its fee (Pix.cpp:319-320).
std::optional<std::int64_t> payoutTotal(std::int64_t convertedCents, std::int64_t feeCents) noexcept;

/// What a paid deposit credits, in the base currency: what 4bill says was paid less the link's fee, both
/// converted at the callback's rate (Pix.cpp:570-571). TODO(billing): rates move between the link and the
/// callback, so the credit moves with them (nuance 13); kept.
std::optional<std::int64_t> depositCredit(std::int64_t paidBaseCents, std::int64_t feeBaseCents) noexcept;

} // namespace billing::providers::fourbill
