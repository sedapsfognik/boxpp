#pragma once

// boxpp's `base64` type (spec/types/base64.yaml).
//
// The class, boxpp::Base64, is generated from the spec when boxpp core is
// built: Base64::create(text) validates standard base64 text with '=' padding
// ("" — no data — is valid), value() returns the text, which is what travels
// on the wire. The functions below convert between it and bytes.

#include <cstdint>
#include <vector>

#include <boxpp/types/generated/base64.hpp>

#include <string_view>

namespace boxpp
{

/// The bytes as base64 text.
Base64 encodeBase64(const std::vector<uint8_t>& bytes) noexcept;
Base64 encodeBase64(std::string_view bytes) noexcept;

/// The bytes the text encodes (always succeeds: a Base64 holds valid text).
std::vector<uint8_t> decodeBase64(const Base64& text) noexcept;

} // namespace boxpp
