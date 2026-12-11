#include "ledger/templates/common.h"

#include "ledger/templates/chart.h"

namespace ledger::templates
{

JournalEntrySpec spec(JournalTemplate id, const Meta& meta, JournalEntrySpec body) noexcept
{
  body.templ        = chart::v1(id);
  body.reason       = meta.reason;
  body.service      = meta.service;
  body.actor        = meta.actor;
  body.comment      = meta.comment;
  body.metadataJson = meta.metadataJson;
  return body;
}

JournalEntrySpec makeSpec(JournalTemplate id, const Meta& meta) noexcept
{
  return spec(id, meta, {});
}

std::string shardOf(const std::string& id, std::uint32_t shards) noexcept
{
  if (shards <= 1)
  {
    return "0";
  }
  std::uint64_t h = 1469598103934665603ULL;
  for (const std::uint8_t c : id)
  {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return std::to_string(h % shards);
}

} // namespace ledger::templates
