#pragma once

#include <string_view>

namespace boxpp
{

/// A programming error: logs `message` to stderr and aborts. boxpp never throws
/// (.claude/rules/cpp-code.md, "No throw"); this is only for what can't happen in a
/// correct program (a MIME type registered twice, a resource used before start()),
/// never for anything input, the network or a database can cause.
[[noreturn]] void fatal(std::string_view message) noexcept;

} // namespace boxpp
