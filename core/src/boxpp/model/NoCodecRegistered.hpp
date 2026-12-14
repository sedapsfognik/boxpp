#pragma once

#include <string>

#include <string_view>

namespace boxpp
{

/// "No <what> registered for MIME type: <mime>". Defined out of line (NoCodecRegistered.cpp):
/// GCC 13 reports a false -Warray-bounds on the string it builds once that is inlined into a
/// validator.
std::string noCodecRegistered(std::string_view what, std::string_view mimeType) noexcept;

} // namespace boxpp
