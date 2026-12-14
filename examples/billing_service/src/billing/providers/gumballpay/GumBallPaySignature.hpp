#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <string_view>

namespace billing::providers::gumballpay
{

// Paynet API v2's `control` checksums: SHA-1, lower-case hex, over fields joined without separators
// (today's SHA1Encrypt, Utils.cpp:46-58). std::nullopt only when OpenSSL fails.

/// The sale form's: group_id + client_orderid + the amount in minor units ("1000", not "10.00") + email +
/// the merchant control key (GumBallPayPp.cpp:183-185).
std::optional<std::string> saleFormControl(
  std::string_view groupId, std::string_view clientOrderId, std::int64_t amountCents, std::string_view email, std::string_view controlKey) noexcept;

/// The order status's and create-card-ref's: login + client_orderid + orderid + control key
/// (GumBallPayPp.cpp:308-309, 443-444).
std::optional<std::string> orderControl(std::string_view login, std::string_view clientOrderId, std::string_view orderId, std::string_view controlKey) noexcept;

} // namespace billing::providers::gumballpay
