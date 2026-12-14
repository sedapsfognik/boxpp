#pragma once

// boxpp::bodyPreview — a message body as it goes into a log line.
//
// Text stays readable in any language: printable ASCII, tabs, newlines and
// well-formed UTF-8 (Cyrillic, CJK, emoji, …) are kept as they are. Everything
// that could garble the log is escaped as \xHH: control bytes, C1 controls
// (U+0080–U+009F), invalid or overlong UTF-8, and a multi-byte character cut
// off by the length cap. The preview is capped at maxLength bytes of the body.

#include <cstdint>
#include <string>

namespace boxpp
{

std::string bodyPreview(const std::string& body, std::uint64_t maxLength = 8192) noexcept;

} // namespace boxpp
