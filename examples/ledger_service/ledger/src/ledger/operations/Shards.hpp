#pragma once

#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>

namespace ledger::operations
{

// The shard of a busy house account (HouseRake, HouseRakePointsIssuer) that `id` posts to: stable
// (FNV-1a), so the same hand always lands on the same shard; 0 when there is one shard or none.
std::uint32_t shardOf(const ExternalRefId& id, std::uint32_t shards) noexcept;

} // namespace ledger::operations
