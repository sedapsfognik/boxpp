#pragma once

#include <optional>
#include <string>

namespace billing::withdrawals
{

/// Whether a stored payment_provider_response marks a Risk Manager decision as terminal (today's
/// utils::isTerminalRiskResponse, TransactionResponseUtils.cpp:12-101): `terminal` true, 1, "true" or "1"
/// (any case) on the object, the object being the parsed text, the only element of a one-element array,
/// or a JSON string holding either (unwrapped up to depth 2). Anything else, unparsable text included,
/// is not terminal.
bool isTerminalRiskResponse(const std::optional<std::string>& raw) noexcept;

} // namespace billing::withdrawals
