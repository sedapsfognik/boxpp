#pragma once

#include "logic/core/ProtocolTypes.hpp"

#include <cstdint>

namespace ledger::chart
{

// How many accounts of `type` share its load (per money config, and per aggregator or provider for
// a clearing account): the account builders pick one with getShard (operations/Shards.hpp). house_rake and
// house_rake_points_issuer 16 (always equal: a hand's rake and its points share a shard); 64 for
// the clearing accounts (casino_aggregator_clearing, psp_clearing) and for every house account a
// player's posting books to (house_fee_income, bonus_control_source, tax_payable, the house's
// expenses, …: StandardCatalog says which); every other type 1.
//
// A rule of the chart, never a setting or a request field: a count decides which account a request
// books to, and that account is part of the request's hash, so a count changed under a running
// ledger would refuse a retry as a conflict and split a round over shards. It changes only with the
// code; shards beyond a lowered count keep their balance and still count in the type's sum.
std::uint32_t getShardCount(AccountType type) noexcept;

} // namespace ledger::chart
