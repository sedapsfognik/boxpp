#pragma once

#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::operations
{

// Which of `shards` accounts `id` books to (a hand's house_rake and house_rake_points_issuer, a
// round's casino_aggregator_clearing): stable (FNV-1a), so the same id always lands on the same
// shard; 0 when there is one shard or none. The account builders call it (Accounts.hpp).
std::uint32_t shardOf(const ExternalRefId& id, std::uint32_t shards) noexcept;

// The shard a payment transaction books to (psp_clearing): the same rule over the uuid's text in
// lower case, so a transaction's later events land on its shard whatever case they spell it in.
std::uint32_t shardOf(const boxpp::Uuid& transactionId, std::uint32_t shards) noexcept;

} // namespace ledger::operations
