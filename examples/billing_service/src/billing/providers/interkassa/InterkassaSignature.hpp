#pragma once

#include <map>
#include <optional>
#include <string>

#include <string_view>

namespace billing::providers::interkassa
{

// Interkassa SCI's signature (InterkassaP2PPp.cpp:1096-1154): the values of the fields in byte order of their
// keys, each followed by ':', then the secret key; MD5's raw bytes, base64 with padding (24 characters).

/// The signature of a request we send: only the `ik_` fields are signed (createInterkassaSignature).
/// std::nullopt only when OpenSSL fails.
std::optional<std::string> interkassaSignature(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept;

/// Whether a deposit webhook's fields (decodedBodyForm) carry a valid `ik_sign` (checkInterKassaSignature):
/// '+' becomes ' ' in the fields Interkassa sends with spaces, then every field but `ik_sign` and `is_test`
/// is signed, `ik_` or not, and the received `ik_sign` is percent-decoded a second time before the
/// comparison. False when `ik_sign` is missing. TODO(billing): signing every field, not only the `ik_` ones,
/// rejects a webhook with any extra field (bug B12); kept. TODO(billing): review — changed from today: a
/// missing `ik_sign` threw std::out_of_range (500, bug B24); here it fails the check (400).
bool interkassaWebhookSigned(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept;

} // namespace billing::providers::interkassa
