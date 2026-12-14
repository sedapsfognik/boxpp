#pragma once

#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::operations
{

// The shard of a busy house account (HouseRake, HouseRakePointsIssuer) that `id` posts to: stable
// (FNV-1a), so the same hand always lands on the same shard; 0 when there is one shard or none.
std::uint32_t shardOf(const ExternalRefId& id, std::uint32_t shards) noexcept;

// The shard a payment transaction books to (PspClearing): the same rule over the uuid's text in
// lower case, so a transaction's later events land on its shard whatever case they spell it in.
std::uint32_t shardOf(const boxpp::Uuid& transactionId, std::uint32_t shards) noexcept;

} // namespace ledger::operations
