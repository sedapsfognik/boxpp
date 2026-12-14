#pragma once

#include <optional>
#include <string>

#include <string_view>

namespace billing::providers::payplace
{

// Payplace's callback signature (today's PayplacePp::createPayplaceSignatureRaw, PayplacePp.cpp:1451-1462).

/// base64(SHA1(privateKey + rawBody + privateKey)): the 20 digest bytes in the standard alphabet, padded,
/// no newline (28 characters). The body is the exact bytes received. std::nullopt when OpenSSL fails.
std::optional<std::string> signatureOf(std::string_view privateKey, std::string_view rawBody) noexcept;

/// Whether `received` (the x-signature header) is the body's signature under `privateKey`, compared in
/// constant time. TODO(billing): review — changed from today: today's compare is a plain != (bug B19);
/// here crypto::sameSignature. Today: DepositAPI.cpp:1759, WithdrawalAPI.cpp:2129.
bool signatureMatches(std::string_view received, std::string_view privateKey, std::string_view rawBody) noexcept;

} // namespace billing::providers::payplace
