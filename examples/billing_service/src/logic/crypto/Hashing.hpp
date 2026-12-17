#pragma once

#include <optional>
#include <string>

#include <string_view>

namespace billing::crypto
{

// The digests and MACs the providers sign with (OpenSSL), each as lower-case hex unless its name
// says otherwise. Every one is std::nullopt only when OpenSSL fails, which a caller treats as a
// failed call, never as an empty signature.

std::optional<std::string> md5Hex(std::string_view text) noexcept;
std::optional<std::string> sha1Hex(std::string_view text) noexcept;
std::optional<std::string> sha256Hex(std::string_view text) noexcept;
std::optional<std::string> sha512Hex(std::string_view text) noexcept;
std::optional<std::string> hmacSha256Hex(std::string_view key, std::string_view text) noexcept;
std::optional<std::string> hmacSha512Hex(std::string_view key, std::string_view text) noexcept;
std::optional<std::string> hmacSha1Hex(std::string_view key, std::string_view text) noexcept;
/// The raw digest bytes, base64-encoded (Interkassa-style signatures).
std::optional<std::string> sha256Base64(std::string_view text) noexcept;
std::optional<std::string> md5Base64(std::string_view text) noexcept;
std::optional<std::string> hmacSha256Base64(std::string_view key, std::string_view text) noexcept;
std::optional<std::string> hmacSha512Base64(std::string_view key, std::string_view text) noexcept;

std::string base64Encode(std::string_view bytes) noexcept;
std::optional<std::string> base64Decode(std::string_view text) noexcept;
std::string toUpper(std::string_view text) noexcept;
std::string toLower(std::string_view text) noexcept;
/// Equal in constant time, for comparing a received signature with the expected one.
bool sameSignature(std::string_view received, std::string_view expected) noexcept;

} // namespace billing::crypto
