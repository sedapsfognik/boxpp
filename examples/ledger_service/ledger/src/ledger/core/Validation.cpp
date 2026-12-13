#include "ledger/core/Validation.hpp"

#include "JournalEntryDraftValidator.hpp"

#include <set>

#include <boxpp/CheckedAccess.hpp>

#include <string_view>

namespace ledger
{

namespace
{
bool sameMoneyConfig(const Account& fromAccount, const Account& toAccount) noexcept
{
  return fromAccount.money_type_id() == toAccount.money_type_id() && fromAccount.currency_id() == toAccount.currency_id();
}

std::string typeCode(const Catalog& catalog, const AccountType type) noexcept
{
  const auto* const def = catalog.accountType(type);
  return def ? def->code().value() : ledger_api::toStringStd(type);
}
} // namespace

std::optional<std::string> validateTransfer(const Catalog& catalog, const TemplateDef& templ, const TransferLine& t, const bool reversal) noexcept
{
  if (t.from() == t.to())
  {
    return "transfer from and to are the same ledger account";
  }
  if (!sameMoneyConfig(t.from(), t.to()))
  {
    return "transfer crosses money configs (" + toText(t.from()) + " -> " + toText(t.to()) + ")";
  }
  if (const auto e = catalog.checkAccountShape(t.from()))
  {
    return "from: " + *e;
  }
  if (const auto e = catalog.checkAccountShape(t.to()))
  {
    return "to: " + *e;
  }
  const AccountType from = reversal ? t.to().type_id() : t.from().type_id();
  const AccountType to   = reversal ? t.from().type_id() : t.to().type_id();
  if (!allowsFlow(templ, from, to))
  {
    return "template " + templ.code().value() + " does not allow " + typeCode(catalog, t.from().type_id()) + " -> " + typeCode(catalog, t.to().type_id());
  }
  return std::nullopt;
}

std::optional<std::string> validateSpec(const Catalog& catalog, const JournalEntrySpec& spec, const ServiceName& service, const bool reversal) noexcept
{
  const auto* const templ = catalog.templ(JournalEntryDraftValidator::toJournalTemplateRef(spec));
  if (!templ)
  {
    return "unknown template " + ledger_api::toStringStd(spec.template_id()) + " v" + std::to_string(spec.template_version().value());
  }
  const std::string code = templ->code().value();
  if (!templ->enabled())
  {
    return "template " + code + " is disabled";
  }
  if (!reversal && !allowsReason(*templ, spec.reason_id()))
  {
    return "reason " + ledger_api::toStringStd(spec.reason_id()) + " not allowed for template " + code;
  }
  if (!allowsService(*templ, service))
  {
    return "service " + service.value() + " may not post template " + code;
  }
  if (templ->requires_actor() && (!spec.actor() || !spec.comment()))
  {
    return "template " + code + " requires an actor and a comment";
  }
  std::set<JournalEntryLink> seen;
  for (const auto& link : spec.links())
  {
    if (!catalog.linkType(link.type_id()))
    {
      return "unknown link type " + std::to_string(ledger_api::toInt(link.type_id()));
    }
    if (!seen.insert(link).second)
    {
      return "duplicate link";
    }
  }
  if (spec.transfers().empty() && !spec.planner)
  {
    return "journal entry has no transfers";
  }
  for (const auto& t : spec.transfers())
  {
    if (const auto e = validateTransfer(catalog, *templ, t, reversal))
    {
      return e;
    }
  }
  for (const auto& account : spec.reads())
  {
    if (const auto e = catalog.checkAccountShape(account))
    {
      return "read: " + *e;
    }
  }
  for (const auto& account : spec.close_after())
  {
    if (const auto e = catalog.checkAccountShape(account))
    {
      return "close_after: " + *e;
    }
  }
  return std::nullopt;
}

namespace
{
// FNV-1a 64. Not cryptographic; it only has to tell two different requests apart. The bytes it
// reads, in this order, are those of the hashes already stored: keep them.
class Fnv
{
public:
  void byte(const std::uint8_t b) noexcept
  {
    hash_ ^= b;
    hash_ *= 1099511628211ULL;
  }

  // Least significant byte first: the bytes of the value in memory on the little-endian machines
  // the hashes were first computed on, so a stored request hash keeps matching.
  void u64(const std::uint64_t v) noexcept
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
    u64(s.has_value() ? 1 : 0);
    if (s)
    {
      str(*s);
    }
  }

  void account(const Account& hashedAccount) noexcept
  {
    u64(ledger_api::toInt(hashedAccount.type_id()));
    u64(hashedAccount.owner_id().value());
    u64(ledger_api::toInt(hashedAccount.money_type_id()));
    u64(ledger_api::toInt(hashedAccount.currency_id()));
    str(hashedAccount.ref().value());
  }

  // 16 lowercase hex digits, most significant first.
  std::string hex() const noexcept
  {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::string out;
    out.reserve(16);
    for (std::int32_t shift = 60; shift >= 0; shift -= 4)
    {
      out.push_back(boxpp::charAt(kDigits, (hash_ >> shift) & 0xF));
    }
    return out;
  }

private:
  std::uint64_t hash_ = 1469598103934665603ULL;
};
} // namespace

std::string requestHash(const JournalEntrySpec& spec, const ServiceName& service) noexcept
{
  Fnv f;
  f.u64(ledger_api::toInt(spec.template_id()));
  f.u64(spec.template_version().value());
  f.u64(ledger_api::toInt(spec.reason_id()));
  f.str(service.value());
  f.u64(spec.links().size());
  for (const auto& l : std::set<JournalEntryLink>(spec.links().begin(), spec.links().end()))
  {
    f.u64(ledger_api::toInt(l.type_id()));
    f.str(l.ref().value());
  }
  f.u64(spec.transfers().size());
  for (const auto& t : spec.transfers())
  {
    f.account(t.from());
    f.account(t.to());
    f.u64(static_cast<std::uint64_t>(t.amount().value()));
    f.optStr(t.group_ref() ? std::optional<std::string>(t.group_ref()->value()) : std::nullopt);
  }
  f.u64(spec.reads().size());
  for (const auto& account : spec.reads())
  {
    f.account(account);
  }
  f.u64(spec.acts_on().size());
  for (const auto& id : spec.acts_on())
  {
    f.u64(id.value());
  }
  f.u64(spec.close_after().size());
  for (const auto& account : spec.close_after())
  {
    f.account(account);
  }
  f.u64(spec.planner ? 1 : 0);
  // An absent planner input hashes as the empty one did.
  f.str(spec.planner_input().value_or(std::string()));
  return f.hex();
}

} // namespace ledger
