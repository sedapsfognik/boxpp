#pragma once

#include "ledger/core/types.h"

#include <optional>
#include <string>

namespace ledger::templates
{

// Who posts and why: the same for every template call.
struct Meta
{
  std::string service;
  ReasonCode reason = 0; // the platform's reason code (today an UpdateBalanceReason value)
  std::optional<std::string> actor;
  std::optional<std::string> comment;
  std::optional<std::string> metadataJson;
};

JournalEntrySpec makeSpec(TemplateId id, const Meta& meta);

// Stable shard for a string id (FNV-1a), so the same hand always lands on the same shard.
std::string shardOf(const std::string& id, std::uint32_t shards);

template<class T>
struct Result
{
  std::optional<T> value;
  std::string error;
  bool ok() const
  {
    return value.has_value();
  }
  static Result fail(std::string e)
  {
    return Result{ std::nullopt, std::move(e) };
  }
};

} // namespace ledger::templates
