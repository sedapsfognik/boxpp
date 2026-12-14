#pragma once

#include <string_view>

namespace billing::providers::p2pay
{

/// Whether `data` (a webhook's `data` text, exactly as received) carries P2Pay's signature: `signatureBase64`
/// is a DER-encoded ECDSA signature, base64, over SHA-256 of `data`, verified with P2Pay's public key
/// (`publicKeyPem`, a PEM SubjectPublicKeyInfo; P-192 in today's default). False for an empty key, a
/// signature that isn't base64 or DER, a key OpenSSL can't read, or a signature that doesn't verify.
/// TODO(billing): review — changed from today: the call site was inverted (`if (checkSignature(…)) throw`),
/// so any unsigned webhook passed and a genuine one was refused (bug 1); here the signature must verify.
/// The check is EVP_DigestVerify instead of the deprecated EC_KEY / ECDSA_do_verify (bug 10), and frees
/// what it allocates (today the decoded signature leaked on every call, bug 3). Today: P2PayPp.cpp:215-286.
bool signedByP2Pay(std::string_view data, std::string_view signatureBase64, std::string_view publicKeyPem) noexcept;

} // namespace billing::providers::p2pay
