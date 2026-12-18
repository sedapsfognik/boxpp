#include "psps/monofop/MonoFopSignature.hpp"

#include "generated/cpp/clients/MonobankApiApiClient.hpp"
#include "generated/cpp/models/psps/MonoFopPublicKey.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/crypto/Hashing.hpp"
#include "psps/transport/HeaderTransport.hpp"
#include "psps/transport/PspClientSettings.hpp"
#include "service/BillingService.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

namespace billing::psps::monofop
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

boxpp::ServiceResult<std::string> getPublicKey(const BillingService& billing, const MonoFopSettings& settings) noexcept
{
  // TODO(billing): today a Content-Type: application/json header on a GET without a body (bug #19); kept.
  const auto transport = std::make_shared<HeaderTransport>(billing.clientTransport(),
                                                           std::map<std::string, std::string>{
                                                             {"x-token", settings.secret_key()},
                                                             {"content-type", "application/json"},
                                                           });

  const billing_api::MonobankApiApiClient monobank(transport, getPspClientSettings(settings.merchant_api_base_url(), settings.timeout()));
  const boxpp::ClientResult<MonoFopPublicKey> publicKey = monobank.getPublicKey();
  if (!publicKey.ok() || !publicKey.data)
  {
    return boxpp::ServiceResult<std::string>::ofError(internal("error while acquiring Mono public key: " + publicKey.error.value_or("no answer")));
  }

  return boxpp::ServiceResult<std::string>::of(publicKey.data->key());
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

} // namespace billing::psps::monofop
