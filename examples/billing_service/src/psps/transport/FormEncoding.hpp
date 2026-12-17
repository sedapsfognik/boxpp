#pragma once

#include <map>
#include <string>

#include <string_view>

namespace billing
{

// application/x-www-form-urlencoded, both ways, for the providers whose API or webhooks use it
// (docs/DESIGN.md §4). Each provider's notes say how it encodes; these are the plain building
// blocks, and a provider that differs (UnityFinance decodes the whole body first) says so where it
// parses.

/// Percent-decodes `text`; `plusIsSpace` turns '+' into ' ' (the form convention). A '%' not followed
/// by two hex digits is kept as it is.
std::string percentDecode(std::string_view text, bool plusIsSpace) noexcept;

/// Percent-encodes everything but RFC 3986's unreserved characters.
std::string percentEncode(std::string_view text) noexcept;

/// `key=value&…` into a map: each key and value percent-decoded on its own (`plusIsSpace` as above);
/// a pair without '=' is skipped, a repeated key keeps its last value.
std::map<std::string, std::string> decodeForm(std::string_view body, bool plusIsSpace) noexcept;

/// The map as `key=value&…`, keys in the map's order, each key and value percent-encoded.
std::string encodeForm(const std::map<std::string, std::string>& fields) noexcept;

} // namespace billing
