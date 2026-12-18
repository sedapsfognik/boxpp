#pragma once

#include "logic/core/ProtocolTypes.hpp"

#include <cstdint>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::operations
{

// Which of `shards` accounts `id` books to (a hand's house_rake and house_rake_points_issuer, a
// round's casino_aggregator_clearing): stable (FNV-1a), so the same id always lands on the same
// shard; 0 when there is one shard or none. The account builders call it (Accounts.hpp).
std::uint32_t getShard(const ExternalRefId& id, std::uint32_t shards) noexcept;

// The shard a payment transaction books to (psp_clearing): the same rule over the uuid's text in
// lower case, so a transaction's later events land on its shard whatever case they spell it in.
std::uint32_t getShard(const boxpp::Uuid& transactionId, std::uint32_t shards) noexcept;

// The shard of a house account a player's posting books to (house_fee_income, bonus_control_source,
// tax_payable, …): the same rule over the player id in decimal, so a player's postings and their
// reversals meet on one shard.
std::uint32_t getShard(const PlayerId& playerId, std::uint32_t shards) noexcept;

// The shard of an opening balance's counterpart (house_opening_balance): by the opened account's
// owner, a player or 0 for the house.
std::uint32_t getShard(const OwnerId& ownerId, std::uint32_t shards) noexcept;

} // namespace ledger::operations
