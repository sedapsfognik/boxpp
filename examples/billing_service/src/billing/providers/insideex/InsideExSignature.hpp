#pragma once

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include <string_view>

namespace billing::providers::insideex
{

/// The signature of an InsideEx callback (today's createInsideExSignature, InsideExPp.cpp:975-997): the
/// JSON array [data, apiKey] written compact with the object keys sorted (nlohmann::json keeps them in a
/// std::map, as today's json_t does), every whitespace character removed from the whole text (inside
/// string values and the key too), SHA-256, lower-case hex. `data` is the callback's `data` object as
/// parsed. std::nullopt only when OpenSSL fails.
/// TODO(billing): the signature is over our re-serialisation of the parsed JSON, not the bytes InsideEx
/// signed: a number nlohmann prints differently (321.0 → 321.0, 1e2 → 100.0) breaks it; kept as today.
std::optional<std::string> callbackSignature(const nlohmann::json& data, std::string_view apiKey) noexcept;

/// The text callbackSignature() hashes, for the tests and for a support engineer comparing signatures.
std::string signedText(const nlohmann::json& data, std::string_view apiKey) noexcept;

} // namespace billing::providers::insideex
