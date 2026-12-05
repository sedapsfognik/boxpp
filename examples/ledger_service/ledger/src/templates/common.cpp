#include "ledger/templates/chart.h"
#include "ledger/templates/common.h"

namespace ledger::templates
{

JournalEntrySpec makeSpec(TemplateId id, const Meta& meta)
{
  JournalEntrySpec s;
  s.templ        = chart::tpl::v1(id);
  s.reason       = meta.reason;
  s.service      = meta.service;
  s.actor        = meta.actor;
  s.comment      = meta.comment;
  s.metadataJson = meta.metadataJson;
  return s;
}

std::string shardOf(const std::string& id, std::uint32_t shards)
{
  if (shards <= 1)
    return "0";
  std::uint64_t h = 1469598103934665603ULL;
  for (unsigned char c : id)
  {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return std::to_string(h % shards);
}

} // namespace ledger::templates
