#pragma once

#include "generated/cpp/enums/KvitumCurrencyCode.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include <string_view>

namespace billing::providers::kvitum
{

// Kvitum's signatures: SHA-256, lower-case hex, of values joined with ':' and the secret key appended
// without a separator (https://apikvitumen.docs.apiary.io/#introduction/getting-started-with-api/signature-formation-rules).
// Each is std::nullopt only when OpenSSL fails.

/// The payment page's `sign` (today's createRequestSignature, KvitumPp.cpp:406-430): the four mandatory
/// parameters in alphabetical order, "{amount}:{currency}:{shop_id}:{shop_order_id}{secretKey}".
/// TODO(billing): callback_url, success_url, failed_url, customer_id and lang are not signed, so the player
/// can change them in the browser (bug 10); kept. Today: KvitumPp.cpp:412.
std::optional<std::string> pageSignature(
  std::int64_t amount, billing_api::KvitumCurrencyCode currency, std::uint16_t shopId, std::string_view orderId, std::string_view secretKey) noexcept;

/// A callback's expected `sign` (today's createWebhookSignature, KvitumPp.cpp:432-465): every field of a
/// fixed list present with a value that is neither empty nor "null", in byte-wise name order, joined with
/// ':'; that text percent-decoded once more, every '+' made a space, and the key appended. std::nullopt as
/// well when no listed field has a value. TODO(billing): today that case pops from an empty string
/// (undefined behaviour, bug 7); here it signs nothing, so the check fails. Today: KvitumPp.cpp:456.
std::optional<std::string> callbackSignature(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept;

/// Whether a callback's fields carry Kvitum's signature (today's checkSignatures, KvitumPp.cpp:350-361):
/// a non-empty `sign` equal to callbackSignature() with `secretKey`.
/// TODO(billing): review — changed from today: a callback with is_test=true was checked against the
/// literal key "DummySecretKey", so anyone could sign one and credit any amount (bug 1). Here is_test=true
/// is refused unless `allowTestMode` (billing's test builds), and then checked with the configured key like
/// any other. Today: KvitumPp.cpp:357-358.
/// TODO(billing): today's comparison was a plain ==; this one is constant-time (bug 17).
bool callbackSigned(const std::map<std::string, std::string>& fields, std::string_view secretKey, bool allowTestMode) noexcept;

} // namespace billing::providers::kvitum
