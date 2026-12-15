#include "billing/providers/fourbill/FourBillAuthentication.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/crypto/Hashing.hpp"
#include "generated/cpp/models/providers/FourBillAuthValidator.hpp"

#include <chrono>

namespace billing::providers::fourbill
{

std::optional<billing_api::Md5Hash> authHash(std::uint64_t pointId, std::string_view secretKey, std::uint64_t key) noexcept
{
  // boost::format("%1%%2%%3%") of point, secret and key, then md5hex lower-cased (Util.cpp:88-97).
  const std::string text                = std::to_string(pointId) + std::string(secretKey) + std::to_string(key);
  const std::optional<std::string> hash = crypto::md5Hex(text);
  if (!hash)
  {
    return std::nullopt;
  }
  // A lower-cased hex MD5 is an Md5Hash: create() refuses nothing it gives.
  return billing_api::Md5Hash::create(crypto::toLower(*hash)).value;
}

std::uint64_t sessionKey() noexcept
{
  const std::chrono::seconds sinceEpoch = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
  return static_cast<std::uint64_t>(sinceEpoch.count());
}

std::optional<FourBillAuth> authOf(const FourBillMethodSettings& method, std::uint64_t key) noexcept
{
  const std::optional<billing_api::Md5Hash> hash = authHash(method.point_id(), method.secret_key(), key);
  if (!hash)
  {
    return std::nullopt;
  }
  return expectValid(FourBillAuthValidator::create(FourBillAuth::Fields{
                       .key   = key,
                       .point = method.point_id(),
                       .hash  = *hash,
                     }),
                     "FourBillAuth");
}

} // namespace billing::providers::fourbill
