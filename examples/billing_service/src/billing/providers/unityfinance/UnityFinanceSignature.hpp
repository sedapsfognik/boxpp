#pragma once

#include <map>
#include <optional>
#include <string>

#include <string_view>

namespace billing::providers::unityfinance
{

// UnityFinance's signature (UnityFinancePp.cpp:527-587): the values of the `ik_` fields but `ik_sign`, in byte
// order of their keys, each followed by ':', then the secret key; SHA-256's raw bytes, base64 with padding
// (44 characters). Used both to sign the process call and to check the webhooks.

/// The signature over `fields` (createUnityFinanceSignature; `is_test` is not signed either). std::nullopt
/// only when OpenSSL fails.
std::optional<std::string> unityFinanceSignature(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept;

/// Whether a webhook's fields (decodedBodyForm) carry a valid `ik_sign` (checkUnityFinanceSignature): '+'
/// becomes ' ' in the ten fields UnityFinance sends with spaces, every received `ik_` field is signed (known
/// to billing or not), and the received `ik_sign` is percent-decoded a second time before the comparison.
/// False when `ik_sign` is missing. TODO(billing): the second decode can mangle a signature (bug 8), and a
/// '%2B' in one of the ten fields becomes a space (bug 7); kept.
bool unityFinanceWebhookSigned(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept;

} // namespace billing::providers::unityfinance
