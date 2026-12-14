#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/providers/MonoFopSettings.hpp"

#include <string>

#include <string_view>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::monofop
{

// Monobank's webhook signature: X-Sign is base64 of a DER ECDSA signature, SHA-256, over the body; the key is
// Monobank's, fetched from its merchant API (today's checkSignatures, getApiPublicKey and
// OpenSSLTools::verifyEcdsaSecp256k1, MonoFopPp.cpp:613-643, OpenSSLTools.cpp:243-306).

/// Monobank's public key (base64 of a PEM public key), fetched with the merchant token in X-Token.
/// TODO(billing): fetched on every webhook, as today (bug #2): a Monobank outage fails every webhook and each
/// one waits for the call. Cache it and fetch again only when a signature fails. Kept.
Outcome<std::string> fetchPublicKey(const Billing& billing, const MonoFopSettings& settings) noexcept;

/// Whether `base64Signature` signs `body` with `base64PublicKey` (EVP_DigestVerify, SHA-256; the curve is the
/// key's). False for a key or a signature that doesn't decode, as today.
bool verifySignature(std::string_view base64Signature, std::string_view base64PublicKey, std::string_view body) noexcept;

} // namespace billing::providers::monofop
