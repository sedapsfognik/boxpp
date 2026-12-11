#pragma once

#include "ledger/core/errors.h"
#include "ledger/core/types.h"

#include <optional>
#include <string>

namespace ledger::templates
{

// Who posts and why: the same for every template call.
struct Meta
{
  std::string service;
  UpdateBalanceReason reason{}; // the platform's reason
  std::optional<std::string> actor        = std::nullopt;
  std::optional<std::string> comment      = std::nullopt;
  std::optional<std::string> metadataJson = std::nullopt;
};

// A template's entry in one expression: `body` (key, links, transfers, reads, planner, ...) with the
// template, the reason and the posting service from `meta`:
//   return spec(JournalTemplate::DepositHeld, meta, { .idempotencyKey = key, .transfers = { … } });
JournalEntrySpec spec(JournalTemplate id, const Meta& meta, JournalEntrySpec body) noexcept;
// An entry with nothing in it yet (tests build their own transfers on it).
JournalEntrySpec makeSpec(JournalTemplate id, const Meta& meta) noexcept;

// Stable shard for a string id (FNV-1a), so the same hand always lands on the same shard.
std::string shardOf(const std::string& id, std::uint32_t shards) noexcept;

} // namespace ledger::templates
