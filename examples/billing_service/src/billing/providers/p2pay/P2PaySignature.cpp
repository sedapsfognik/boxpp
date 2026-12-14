#include "billing/providers/p2pay/P2PaySignature.hpp"

#include "billing/crypto/Hashing.hpp"

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

namespace billing::providers::p2pay
{

namespace
{

/// P2Pay's public key from its PEM text; null when OpenSSL can't read it.
std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> publicKeyOf(std::string_view pem) noexcept
{
  std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> none(nullptr, &EVP_PKEY_free);
  if (pem.size() > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()))
  {
    return none;
  }
  // BIO_new_mem_buf only reads the buffer, which outlives the BIO; the size is checked above.
  const std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), &BIO_free);
  if (!bio)
  {
    return none;
  }
  return std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>(PEM_read_bio_PUBKEY(bio.get(), nullptr, nullptr, nullptr), &EVP_PKEY_free);
}

bool verifies(EVP_PKEY* key, const std::string& signature, std::string_view data) noexcept
{
  const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
  if (!context || EVP_DigestVerifyInit(context.get(), nullptr, EVP_sha256(), nullptr, key) != 1)
  {
    return false;
  }
  // OpenSSL's C API takes the bytes as unsigned char; both buffers outlive the call.
  const unsigned char* const signatureBytes = reinterpret_cast<const unsigned char*>(signature.data()); // safe: C boundary, see above
  const unsigned char* const dataBytes      = reinterpret_cast<const unsigned char*>(data.data());      // safe: C boundary, see above
  return EVP_DigestVerify(context.get(), signatureBytes, signature.size(), dataBytes, data.size()) == 1;
}

} // namespace

bool signedByP2Pay(std::string_view data, std::string_view signatureBase64, std::string_view publicKeyPem) noexcept
{
  if (publicKeyPem.empty())
  {
    return false;
  }
  const std::optional<std::string> signature = crypto::base64Decode(signatureBase64);
  if (!signature || signature->empty())
  {
    return false;
  }
  const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key = publicKeyOf(publicKeyPem);
  const bool valid                                              = key && verifies(key.get(), *signature, data);
  if (!valid)
  {
    // A refused signature leaves OpenSSL's reasons on this thread's error queue; they are not ours to keep.
    ERR_clear_error();
  }
  return valid;
}

} // namespace billing::providers::p2pay
