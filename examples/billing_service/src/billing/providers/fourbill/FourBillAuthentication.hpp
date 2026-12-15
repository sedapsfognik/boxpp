#pragma once

#include "generated/cpp/models/providers/FourBillAuth.hpp"
#include "generated/cpp/models/providers/FourBillMethodSettings.hpp"
#include "generated/cpp/types/Md5Hash.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <string_view>

namespace billing::providers::fourbill
{

// The `auth` object every 4bill call carries in its body (today's prepareAuthData, FourBillPp.cpp:273-286).

/// hash = lower-case hex MD5 of the point id, the secret and the key, the numbers as decimal text, nothing
/// between them. std::nullopt only when OpenSSL fails.
std::optional<billing_api::Md5Hash> authHash(std::uint64_t pointId, std::string_view secretKey, std::uint64_t key) noexcept;

/// The session key: the Unix time in seconds (4bill's "unixtime as a key value").
std::uint64_t sessionKey() noexcept;

/// The auth object of one method for `key`. std::nullopt only when OpenSSL fails.
std::optional<FourBillAuth> authOf(const FourBillMethodSettings& method, std::uint64_t key) noexcept;

} // namespace billing::providers::fourbill
