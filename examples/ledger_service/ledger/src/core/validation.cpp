#include "ledger/core/validation.h"

#include <cinttypes>
#include <cstdio>
#include <set>

namespace ledger
{

std::optional<std::string> validateTransfer(const Catalog& catalog, const TemplateDef& templ, const TransferSpec& t, bool reversal)
{
  if (t.amount <= 0)
  {
    return "transfer amount must be > 0";
  }
  if (t.from == t.to)
  {
    return "transfer from and to are the same ledger account";
  }
  if (t.from.unit != t.to.unit)
  {
    return "transfer crosses units (" + t.from.toString() + " -> " + t.to.toString() + ")";
  }
  if (auto e = catalog.checkKeyShape(t.from))
  {
    return "from: " + *e;
  }
  if (auto e = catalog.checkKeyShape(t.to))
  {
    return "to: " + *e;
  }
  if (t.from.ref.size() > kMaxAccountRef || t.to.ref.size() > kMaxAccountRef)
  {
    return "account ref too long";
  }
  if (t.groupRef && (t.groupRef->empty() || t.groupRef->size() > kMaxGroupRef))
  {
    return "invalid group ref";
  }
  auto flow = reversal ? std::make_pair(t.to.type, t.from.type) : std::make_pair(t.from.type, t.to.type);
  if (!templ.flows.count(flow))
  {
    const auto* from = catalog.accountType(t.from.type);
    const auto* to   = catalog.accountType(t.to.type);
    return "template " + templ.code + " does not allow " + from->code + " -> " + to->code;
  }
  return std::nullopt;
}

std::optional<std::string> validateSpec(const Catalog& catalog, const JournalEntrySpec& spec, bool reversal)
{
  const auto* templ = catalog.templ(spec.templ);
  if (!templ)
  {
    return "unknown template " + ledger_api::toStringStd(spec.templ.id) + " v" + std::to_string(spec.templ.version);
  }
  if (!templ->enabled)
  {
    return "template " + templ->code + " is disabled";
  }
  if (!reversal && !templ->reasons.empty() && !templ->reasons.count(spec.reason))
  {
    return "reason " + ledger_api::toStringStd(spec.reason) + " not allowed for template " + templ->code;
  }
  if (spec.service.empty() || spec.service.size() > kMaxService)
  {
    return "invalid service";
  }
  if (!templ->services.empty() && !templ->services.count(spec.service))
  {
    return "service " + spec.service + " may not post template " + templ->code;
  }
  if (templ->requiresActor && (!spec.actor || spec.actor->empty() || !spec.comment || spec.comment->empty()))
  {
    return "template " + templ->code + " requires an actor and a comment";
  }
  if (spec.actor && spec.actor->size() > kMaxActor)
  {
    return "actor too long";
  }
  if (spec.comment && spec.comment->size() > kMaxComment)
  {
    return "comment too long";
  }
  if (spec.idempotencyKey && (spec.idempotencyKey->empty() || spec.idempotencyKey->size() > kMaxIdempotencyKey))
  {
    return "invalid idempotency key";
  }
  std::set<Link> seen;
  for (const auto& link : spec.links)
  {
    if (!catalog.linkType(link.type))
    {
      return "unknown link type " + std::to_string(ledger_api::toInt(link.type));
    }
    if (link.ref.empty() || link.ref.size() > kMaxLinkRef)
    {
      return "invalid link ref";
    }
    if (!seen.insert(link).second)
    {
      return "duplicate link";
    }
  }
  if (spec.transfers.empty() && !spec.planner)
  {
    return "journal entry has no transfers";
  }
  for (const auto& t : spec.transfers)
  {
    if (auto e = validateTransfer(catalog, *templ, t, reversal))
    {
      return e;
    }
  }
  for (const auto& k : spec.reads)
  {
    if (auto e = catalog.checkKeyShape(k))
    {
      return "read: " + *e;
    }
  }
  for (const auto& k : spec.closeAfter)
  {
    if (auto e = catalog.checkKeyShape(k))
    {
      return "closeAfter: " + *e;
    }
  }
  return std::nullopt;
}

namespace
{
// FNV-1a 64. Not cryptographic; it only has to tell two different requests apart.
struct Fnv
{
  std::uint64_t h = 1469598103934665603ULL;

  void bytes(const void* data, std::uint64_t n)
  {
    const auto* const p = static_cast<const std::uint8_t*>(data);
    for (std::uint64_t i = 0; i < n; ++i)
    {
      h ^= p[i];
      h *= 1099511628211ULL;
    }
  }

  void u64(std::uint64_t v)
  {
    bytes(&v, sizeof v);
  }

  void str(const std::string& s)
  {
    u64(s.size());
    bytes(s.data(), s.size());
  }

  void optStr(const std::optional<std::string>& s)
  {
    u64(s.has_value());
    if (s)
    {
      str(*s);
    }
  }

  void key(const AccountKey& k)
  {
    u64(ledger_api::toInt(k.type));
    u64(k.owner);
    u64(ledger_api::toInt(k.unit.moneyType));
    u64(ledger_api::toInt(k.unit.currency));
    str(k.ref);
  }
};
} // namespace

std::string requestHash(const JournalEntrySpec& spec)
{
  Fnv f;
  f.u64(ledger_api::toInt(spec.templ.id));
  f.u64(spec.templ.version);
  f.u64(ledger_api::toInt(spec.reason));
  f.str(spec.service);
  f.u64(spec.links.size());
  for (const auto& l : std::set<Link>(spec.links.begin(), spec.links.end()))
  {
    f.u64(ledger_api::toInt(l.type));
    f.str(l.ref);
  }
  f.u64(spec.transfers.size());
  for (const auto& t : spec.transfers)
  {
    f.key(t.from);
    f.key(t.to);
    f.u64(static_cast<std::uint64_t>(t.amount));
    f.optStr(t.groupRef);
  }
  f.u64(spec.reads.size());
  for (const auto& k : spec.reads)
  {
    f.key(k);
  }
  f.u64(spec.actsOn.size());
  for (const auto id : spec.actsOn)
  {
    f.u64(id);
  }
  f.u64(spec.closeAfter.size());
  for (const auto& k : spec.closeAfter)
  {
    f.key(k);
  }
  f.u64(spec.planner ? 1 : 0);
  f.str(spec.plannerInput);
  char buf[17];
  std::snprintf(buf, sizeof buf, "%016" PRIx64, f.h);
  return buf;
}

} // namespace ledger
