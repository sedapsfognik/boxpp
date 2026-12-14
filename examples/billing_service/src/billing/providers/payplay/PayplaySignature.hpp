#pragma once

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include <string_view>

namespace billing::providers::payplay
{

/// The signature of a Payplay callback (today's createPayplaySignature, PayplayPp.cpp:945-962): the body as
/// parsed into an ordered JSON (keys in the order received), written again compact (nlohmann's dump(): no
/// spaces, non-ASCII as raw UTF-8, numbers as nlohmann prints them), every '/' then written '\/' (PHP's
/// json_encode style), HMAC-SHA256 with `key`, lower-case hex. std::nullopt for an empty payload (today a
/// 400, never reached: the callers require `transaction`) or when OpenSSL fails.
/// TODO(billing): the signature is over our re-serialisation, not the raw body Payplay signed (bug 6): a
/// \uXXXX escape, a float printed differently ("9.910000" stays a string, but 9.910000 as a number would be
/// 9.91) or a duplicate key breaks it. Kept as today; the raw body is request.body() when Payplay confirms
/// it signs exactly those bytes.
std::optional<std::string> callbackSignature(const nlohmann::ordered_json& payload, std::string_view key) noexcept;

/// The text callbackSignature() signs, for the tests and for a support engineer comparing signatures.
std::string signedText(const nlohmann::ordered_json& payload) noexcept;

} // namespace billing::providers::payplay
