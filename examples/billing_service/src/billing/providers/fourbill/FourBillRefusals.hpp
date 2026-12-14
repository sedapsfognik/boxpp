#pragma once

#include "generated/cpp/models/providers/FourBillError.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace billing::providers::fourbill
{

// When 4bill refused a call, and how today's code words it (FourBillPp.cpp:94-121, 199-226, 245-268).

/// 4bill's `error` refuses when it is there with a code other than 0, or with no code (today's
/// error.at("code") threw, which failed the call the same way).
bool isRefusal(const std::optional<FourBillError>& error) noexcept;

/// Today's text of a refused call: "response code: '<status>', reason: '<reason>', response body: '<body>'".
std::string refusalText(std::int32_t statusCode, const std::string& reason, const std::string& body) noexcept;

} // namespace billing::providers::fourbill
