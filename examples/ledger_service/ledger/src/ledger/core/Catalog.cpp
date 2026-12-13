#include "ledger/core/Catalog.hpp"

#include "JournalTemplateRefValidator.hpp"
#include "TemplateDefValidator.hpp"

#include <algorithm>
#include <string>

namespace ledger
{

namespace
{
template<class Map>
const typename Map::mapped_type* find(const Map& map, const typename Map::key_type& key) noexcept
{
  const auto it = map.find(key);
  return it == map.end() ? nullptr : &it->second;
}

std::string name(const AccountType type) noexcept
{
  return ledger_api::toStringStd(type);
}

std::string name(const JournalTemplateRef& ref) noexcept
{
  return ledger_api::toStringStd(ref.template_id()) + " v" + std::to_string(ref.template_version().value());
}
} // namespace

bool allowsFlow(const TemplateDef& templ, const AccountType from, const AccountType to) noexcept
{
  return std::any_of(templ.flows().begin(),
                     templ.flows().end(),
                     [from, to](const AccountFlow& flow) noexcept
                     {
                       return flow.from_type_id() == from && flow.to_type_id() == to;
                     });
}

bool allowsReason(const TemplateDef& templ, const UpdateBalanceReason reason) noexcept
{
  return templ.reasons().empty() || std::find(templ.reasons().begin(), templ.reasons().end(), reason) != templ.reasons().end();
}

bool allowsService(const TemplateDef& templ, const ServiceName& service) noexcept
{
  return templ.services().empty() || std::find(templ.services().begin(), templ.services().end(), service) != templ.services().end();
}

std::optional<std::string> Catalog::fail(std::string error) noexcept
{
  errors_.push_back(error);
  return error;
}

std::optional<std::string> Catalog::addOwnerType(const OwnerTypeDef& def) noexcept
{
  return ownerTypes_.emplace(def.id(), def).second ? std::nullopt : fail("duplicate owner type " + ledger_api::toStringStd(def.id()));
}

std::optional<std::string> Catalog::addRefType(const RefTypeDef& def) noexcept
{
  return refTypes_.emplace(def.id(), def).second ? std::nullopt : fail("duplicate ref type " + ledger_api::toStringStd(def.id()));
}

std::optional<std::string> Catalog::addLinkType(const LinkTypeDef& def) noexcept
{
  return linkTypes_.emplace(def.id(), def).second ? std::nullopt : fail("duplicate link type " + ledger_api::toStringStd(def.id()));
}

std::optional<std::string> Catalog::addAccountType(const AccountTypeDef& def) noexcept
{
  const std::string code = def.code().value();
  if (!ownerType(def.owner_type_id()))
  {
    return fail("account type " + code + ": unknown owner type");
  }
  if (def.ref_type_id() && !refType(*def.ref_type_id()))
  {
    return fail("account type " + code + ": unknown ref type");
  }
  const bool codeTaken = std::any_of(accountTypes_.begin(),
                                     accountTypes_.end(),
                                     [&def](const auto& entry) noexcept
                                     {
                                       return entry.second.code() == def.code();
                                     });
  if (codeTaken)
  {
    return fail("duplicate account type code " + code);
  }
  return accountTypes_.emplace(def.id(), def).second ? std::nullopt : fail("duplicate account type " + name(def.id()));
}

std::optional<std::string> Catalog::addTemplate(const TemplateDef& def) noexcept
{
  for (const auto& flow : def.flows())
  {
    if (!accountType(flow.from_type_id()) || !accountType(flow.to_type_id()))
    {
      return fail("template " + def.code().value() + ": flow references an unknown account type");
    }
  }
  const JournalTemplateRef ref = TemplateDefValidator::toJournalTemplateRef(def);
  return templates_.emplace(ref, def).second ? std::nullopt : fail("duplicate template " + name(ref));
}

std::optional<std::string> Catalog::addBalanceLink(const BalanceLink& link) noexcept
{
  const std::string linkName = link.name().value();
  if (!accountType(link.source_type_id()) || !accountType(link.target_type_id()))
  {
    return fail("balance link " + linkName + ": unknown account type");
  }
  if (!link.targetMoneyConfig)
  {
    return fail("balance link " + linkName + ": no target money config");
  }
  balanceLinks_.push_back(link);
  return std::nullopt;
}

std::optional<std::string> Catalog::addOwnerType(const Result<OwnerTypeDef>& def) noexcept
{
  return def.value ? addOwnerType(*def.value) : fail("owner type: " + def.error);
}

std::optional<std::string> Catalog::addRefType(const Result<RefTypeDef>& def) noexcept
{
  return def.value ? addRefType(*def.value) : fail("ref type: " + def.error);
}

std::optional<std::string> Catalog::addLinkType(const Result<LinkTypeDef>& def) noexcept
{
  return def.value ? addLinkType(*def.value) : fail("link type: " + def.error);
}

std::optional<std::string> Catalog::addAccountType(const Result<AccountTypeDef>& def) noexcept
{
  return def.value ? addAccountType(*def.value) : fail("account type: " + def.error);
}

std::optional<std::string> Catalog::addTemplate(const Result<TemplateDef>& def) noexcept
{
  return def.value ? addTemplate(*def.value) : fail("template: " + def.error);
}

std::optional<std::string> Catalog::addBalanceLink(const Result<BalanceLinkDef>& def, TargetMoneyConfig targetMoneyConfig) noexcept
{
  return def.value ? addBalanceLink(BalanceLink(*def.value, std::move(targetMoneyConfig))) : fail("balance link: " + def.error);
}

std::optional<std::string> Catalog::changeTemplate(const JournalTemplateRef& ref, const std::function<void(TemplateDef::Fields&)>& change) noexcept
{
  const auto it = templates_.find(ref);
  if (it == templates_.end())
  {
    return fail("unknown template " + name(ref));
  }
  auto fields = it->second.fields();
  change(fields);
  const auto changed = made(TemplateDefValidator::create(fields));
  if (!changed.value)
  {
    return fail("template " + name(ref) + ": " + changed.error);
  }
  it->second = *changed.value;
  return std::nullopt;
}

std::optional<std::string> Catalog::setTemplateEnabled(const JournalTemplateRef& ref, const bool enabled) noexcept
{
  return changeTemplate(ref,
                        [enabled](TemplateDef::Fields& f) noexcept
                        {
                          f.enabled = enabled;
                        });
}

std::optional<std::string> Catalog::restrictReasons(const JournalTemplateRef& ref, const std::vector<UpdateBalanceReason>& reasons) noexcept
{
  return changeTemplate(ref,
                        [&reasons](TemplateDef::Fields& f) noexcept
                        {
                          f.reasons = reasons;
                        });
}

std::optional<std::string> Catalog::restrictServices(const JournalTemplateRef& ref, const std::vector<ServiceName>& services) noexcept
{
  return changeTemplate(ref,
                        [&services](TemplateDef::Fields& f) noexcept
                        {
                          f.services = services;
                        });
}

const std::vector<std::string>& Catalog::errors() const noexcept
{
  return errors_;
}

bool Catalog::ok() const noexcept
{
  return errors_.empty();
}

const std::vector<BalanceLink>& Catalog::balanceLinks() const noexcept
{
  return balanceLinks_;
}

const OwnerTypeDef* Catalog::ownerType(const OwnerType id) const noexcept
{
  return find(ownerTypes_, id);
}

const RefTypeDef* Catalog::refType(const RefType id) const noexcept
{
  return find(refTypes_, id);
}

const LinkTypeDef* Catalog::linkType(const LinkType id) const noexcept
{
  return find(linkTypes_, id);
}

const AccountTypeDef* Catalog::accountType(const AccountType id) const noexcept
{
  return find(accountTypes_, id);
}

const TemplateDef* Catalog::templ(const JournalTemplateRef& ref) const noexcept
{
  return find(templates_, ref);
}

std::optional<std::string> Catalog::checkAccountShape(const Account& account) const noexcept
{
  const auto* const type = accountType(account.type_id());
  if (!type)
  {
    return "unknown account type " + name(account.type_id());
  }
  const std::string code  = type->code().value();
  const auto* const owner = ownerType(type->owner_type_id());
  if (!owner)
  {
    return code + ": unknown owner type";
  }
  const bool hasOwner = account.owner_id().value() != 0;
  if (owner->has_owner_id() && !hasOwner)
  {
    return code + ": owner id required";
  }
  if (!owner->has_owner_id() && hasOwner)
  {
    return code + ": owner id must be 0";
  }
  const bool hasRef = !account.ref().value().empty();
  if (type->ref_type_id() && !hasRef)
  {
    return code + ": ref required";
  }
  if (!type->ref_type_id() && hasRef)
  {
    return code + ": takes no ref";
  }
  return std::nullopt;
}

const std::map<OwnerType, OwnerTypeDef>& Catalog::ownerTypes() const noexcept
{
  return ownerTypes_;
}

const std::map<RefType, RefTypeDef>& Catalog::refTypes() const noexcept
{
  return refTypes_;
}

const std::map<LinkType, LinkTypeDef>& Catalog::linkTypes() const noexcept
{
  return linkTypes_;
}

const std::map<AccountType, AccountTypeDef>& Catalog::accountTypes() const noexcept
{
  return accountTypes_;
}

const std::map<JournalTemplateRef, TemplateDef>& Catalog::templates() const noexcept
{
  return templates_;
}

} // namespace ledger
