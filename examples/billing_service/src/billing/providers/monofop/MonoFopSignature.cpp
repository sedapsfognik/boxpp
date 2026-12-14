#include "billing/providers/monofop/MonoFopSignature.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "billing/crypto/Hashing.hpp"
#include "billing/transport/HeaderTransport.hpp"
#include "generated/cpp/clients/MonobankApiApiClient.hpp"
#include "generated/cpp/models/providers/MonoFopPublicKey.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

namespace billing::providers::monofop
{

namespace
{

// A key or a signature this long is not Monobank's: refused before its size is narrowed for OpenSSL.
constexpr std::uint64_t longestKey = 65536;

// OpenSSL's error queue is per thread: emptied on a failure so the next call doesn't see it.
bool failed() noexcept
{
  ERR_clear_error();
  return false;
}

} // namespace

Outcome<std::string> fetchPublicKey(const Billing& billing, const MonoFopSettings& settings) noexcept
{
  // TODO(billing): today a Content-Type: application/json header on a GET without a body (bug #19); kept.
  const auto transport = std::make_shared<HeaderTransport>(billing.transport(),
                                                           std::map<std::string, std::string>{
                                                             {"X-Token", settings.secret_key()},
                                                             {"Content-Type", "application/json"},
                                                           });
  billing_api::MonobankApiApiClient monobank(transport,
                                             billing_api::MonobankApiApiClient::JwtProvider{},
                                             "",
                                             std::string(settings.merchant_api_base_url().value()),
                                             std::chrono::milliseconds(settings.timeout_ms()));
  const boxpp::ClientResult<MonoFopPublicKey> answer = monobank.publicKey();
  if (!answer.ok() || !answer.data)
  {
    return Outcome<std::string>::fail(internal("error while acquiring Mono public key: " + answer.error.value_or("no answer")));
  }
  return Outcome<std::string>::of(answer.data->key());
}

bool verifySignature(std::string_view base64Signature, std::string_view base64PublicKey, std::string_view body) noexcept
{
  const std::optional<std::string> pem       = crypto::base64Decode(base64PublicKey);
  const std::optional<std::string> signature = crypto::base64Decode(base64Signature);
  if (!pem || !signature || pem->size() > longestKey || signature->size() > longestKey)
  {
    return false;
  }
  // safe: OpenSSL's C API reads the PEM text through a memory BIO; the size was checked above
  const std::unique_ptr<BIO, int (*)(BIO*)> bio(BIO_new_mem_buf(pem->data(), static_cast<int>(pem->size())), &BIO_free); // NOLINT: OpenSSL's int
  if (!bio)
  {
    return failed();
  }
  const std::unique_ptr<EVP_PKEY, void (*)(EVP_PKEY*)> key(PEM_read_bio_PUBKEY(bio.get(), nullptr, nullptr, nullptr), &EVP_PKEY_free);
  if (!key)
  {
    return failed();
  }
  const std::unique_ptr<EVP_MD_CTX, void (*)(EVP_MD_CTX*)> context(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
  if (!context)
  {
    return failed();
  }
  if (EVP_DigestVerifyInit(context.get(), nullptr, EVP_sha256(), nullptr, key.get()) != 1)
  {
    return failed();
  }
  // safe: OpenSSL's C API takes the signature and the body as bytes
  const bool verified = EVP_DigestVerify(context.get(),
                                         reinterpret_cast<const std::uint8_t*>(signature->data()), // safe: bytes of a string
                                         signature->size(),
                                         reinterpret_cast<const std::uint8_t*>(body.data()), // safe: bytes of a string
                                         body.size()) == 1;
  return verified ? true : failed();
}

} // namespace billing::providers::monofop
