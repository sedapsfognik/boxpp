#pragma once

#include <optional>
#include <string>

namespace boxpp
{

/// boxpp's error body, `json::Error` in a spec: {"error": "<message>", "code": "<machine code>"},
/// the code only when there is one. Every error boxpp answers by itself (400 invalid input, 401,
/// 404 no route, 500) has this body, and so has every declared `<status>: json::Error`. Defined in
/// the runtime, so a file that answers HTTP compiles no JSON library.
std::string httpErrorJson(const std::string& error, const std::optional<std::string>& code = std::nullopt) noexcept;

} // namespace boxpp
