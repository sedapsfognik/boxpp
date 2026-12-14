#pragma once

#include <cstdint>
#include <string>

namespace billing::providers::insideex
{

/// Today's error object {"error":{"code":<code>,"description":<description>}} as compact JSON text: what
/// today's InsideExPp returned or threw (its exception's text is this JSON), kept where that text lands on a row
/// or in an answer. TODO(billing): one copy per provider until the foundation has it
/// (docs/requests/insideex-payplay.md).
std::string errorJson(std::uint32_t code, const std::string& description) noexcept;

} // namespace billing::providers::insideex
