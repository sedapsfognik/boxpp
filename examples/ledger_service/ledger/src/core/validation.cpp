#include "ledger/core/validation.h"

#include <set>

#include <boxpp/safe.hpp>

#include <string_view>

namespace ledger
{

std::optional<std::string> validateTransfer(const Catalog& catalog, const TemplateDef& templ, const TransferSpec& t, bool reversal) noexcept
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
    const auto* const from = catalog.accountType(t.from.type);
    const auto* const to   = catalog.accountType(t.to.type);
    return "template " + templ.code + " does not allow " + (from ? from->code : ledger_api::toStringStd(t.from.type)) + " -> " +
           (to ? to->code : ledger_api::toStringStd(t.to.type));
  }
  return std::nullopt;
}

std::optional<std::string> validateSpec(const Catalog& catalog, const JournalEntrySpec& spec, bool reversal) noexcept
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

  void byte(std::uint8_t b) noexcept
  {
    h ^= b;
    h *= 1099511628211ULL;
  }

  // Least significant byte first: the bytes of the value in memory on the little-endian machines
  // the hashes were first computed on, so a stored request hash keeps matching.
  void u64(std::uint64_t v) noexcept
  {
    for (std::uint32_t shift = 0; shift < 64; shift += 8)
    {
      byte(static_cast<std::uint8_t>((v >> shift) & 0xFF));
    }
  }

  void str(const std::string& s) noexcept
  {
    u64(s.size());
    for (const char c : s)
    {
      byte(static_cast<std::uint8_t>(c));
    }
  }

  void optStr(const std::optional<std::string>& s) noexcept
  {
    u64(s.has_value());
    if (s)
    {
      str(*s);
    }
  }

  void key(const AccountKey& k) noexcept
  {
    u64(ledger_api::toInt(k.type));
    u64(k.owner);
    u64(ledger_api::toInt(k.unit.moneyType));
    u64(ledger_api::toInt(k.unit.currency));
    str(k.ref);
  }
};
} // namespace

std::string requestHash(const JournalEntrySpec& spec) noexcept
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
  // 16 lowercase hex digits, most significant first.
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string out;
  out.reserve(16);
  for (std::int32_t shift = 60; shift >= 0; shift -= 4)
  {
    out.push_back(boxpp::charAt(kDigits, (f.h >> shift) & 0xF));
  }
  return out;
}

} // namespace ledger
