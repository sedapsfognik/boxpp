#include "ledger/core/catalog.h"

#include <string>

namespace ledger
{

namespace
{
template<class Map>
const typename Map::mapped_type* find(const Map& map, const typename Map::key_type& key)
{
  const auto it = map.find(key);
  return it == map.end() ? nullptr : &it->second;
}

std::string name(AccountType type)
{
  return ledger_api::toStringStd(type);
}
} // namespace

std::optional<std::string> Catalog::fail(std::string error)
{
  errors_.push_back(error);
  return error;
}

std::optional<std::string> Catalog::addOwnerType(OwnerTypeDef def)
{
  const auto id = def.id;
  return ownerTypes_.emplace(id, std::move(def)).second ? std::nullopt : fail("duplicate owner type " + ledger_api::toStringStd(id));
}

std::optional<std::string> Catalog::addRefType(RefTypeDef def)
{
  const auto id = def.id;
  return refTypes_.emplace(id, std::move(def)).second ? std::nullopt : fail("duplicate ref type " + ledger_api::toStringStd(id));
}

std::optional<std::string> Catalog::addLinkType(LinkTypeDef def)
{
  const auto id = def.id;
  return linkTypes_.emplace(id, std::move(def)).second ? std::nullopt : fail("duplicate link type " + ledger_api::toStringStd(id));
}

std::optional<std::string> Catalog::addAccountType(AccountTypeDef def)
{
  if (!ownerType(def.ownerType))
  {
    return fail("account type " + def.code + ": unknown owner type");
  }
  if (def.refType && !refType(*def.refType))
  {
    return fail("account type " + def.code + ": unknown ref type");
  }
  if (accountTypeByCode(def.code))
  {
    return fail("duplicate account type code " + def.code);
  }
  const auto id = def.id;
  return accountTypes_.emplace(id, std::move(def)).second ? std::nullopt : fail("duplicate account type " + name(id));
}

std::optional<std::string> Catalog::addTemplate(TemplateDef def)
{
  for (const auto& [from, to] : def.flows)
  {
    if (!accountType(from) || !accountType(to))
    {
      return fail("template " + def.code + ": flow references an unknown account type");
    }
  }
  const auto ref = def.ref;
  return templates_.emplace(ref, std::move(def)).second ? std::nullopt : fail("duplicate template " + ledger_api::toStringStd(ref.id));
}

std::optional<std::string> Catalog::addBalanceLink(BalanceLinkDef def)
{
  if (!accountType(def.source) || !accountType(def.target))
  {
    return fail("balance link " + def.name + ": unknown account type");
  }
  if (def.ratio == 0)
  {
    return fail("balance link " + def.name + ": ratio is 0");
  }
  if (!def.targetUnit)
  {
    return fail("balance link " + def.name + ": no target unit");
  }
  balanceLinks_.push_back(std::move(def));
  return std::nullopt;
}

TemplateDef* Catalog::mutableTemplate(TemplateRef ref)
{
  const auto it = templates_.find(ref);
  return it == templates_.end() ? nullptr : &it->second;
}

std::optional<std::string> Catalog::setTemplateEnabled(TemplateRef ref, bool enabled)
{
  auto* const t = mutableTemplate(ref);
  if (!t)
  {
    return fail("unknown template " + ledger_api::toStringStd(ref.id));
  }
  t->enabled = enabled;
  return std::nullopt;
}

std::optional<std::string> Catalog::restrictReasons(TemplateRef ref, std::set<UpdateBalanceReason> reasons)
{
  auto* const t = mutableTemplate(ref);
  if (!t)
  {
    return fail("unknown template " + ledger_api::toStringStd(ref.id));
  }
  t->reasons = std::move(reasons);
  return std::nullopt;
}

std::optional<std::string> Catalog::restrictServices(TemplateRef ref, std::set<std::string> services)
{
  auto* const t = mutableTemplate(ref);
  if (!t)
  {
    return fail("unknown template " + ledger_api::toStringStd(ref.id));
  }
  t->services = std::move(services);
  return std::nullopt;
}

const std::vector<std::string>& Catalog::errors() const
{
  return errors_;
}

bool Catalog::ok() const
{
  return errors_.empty();
}

const std::vector<BalanceLinkDef>& Catalog::balanceLinks() const
{
  return balanceLinks_;
}

const OwnerTypeDef* Catalog::ownerType(OwnerType id) const
{
  return find(ownerTypes_, id);
}

const RefTypeDef* Catalog::refType(RefType id) const
{
  return find(refTypes_, id);
}

const LinkTypeDef* Catalog::linkType(LinkType id) const
{
  return find(linkTypes_, id);
}

const AccountTypeDef* Catalog::accountType(AccountType id) const
{
  return find(accountTypes_, id);
}

const TemplateDef* Catalog::templ(TemplateRef ref) const
{
  return find(templates_, ref);
}

const AccountTypeDef* Catalog::accountTypeByCode(const std::string& code) const
{
  for (const auto& [id, def] : accountTypes_)
  {
    if (def.code == code)
    {
      return &def;
    }
  }
  return nullptr;
}

std::optional<std::string> Catalog::checkKeyShape(const AccountKey& key) const
{
  const auto* const type = accountType(key.type);
  if (!type)
  {
    return "unknown account type " + name(key.type);
  }
  const auto* const owner = ownerType(type->ownerType);
  if (owner->hasOwnerId && key.owner == 0)
  {
    return type->code + ": owner id required";
  }
  if (!owner->hasOwnerId && key.owner != 0)
  {
    return type->code + ": owner id must be 0";
  }
  if (type->refType && key.ref.empty())
  {
    return type->code + ": ref required";
  }
  if (!type->refType && !key.ref.empty())
  {
    return type->code + ": takes no ref";
  }
  return std::nullopt;
}

const std::map<OwnerType, OwnerTypeDef>& Catalog::ownerTypes() const
{
  return ownerTypes_;
}

const std::map<RefType, RefTypeDef>& Catalog::refTypes() const
{
  return refTypes_;
}

const std::map<LinkType, LinkTypeDef>& Catalog::linkTypes() const
{
  return linkTypes_;
}

const std::map<AccountType, AccountTypeDef>& Catalog::accountTypes() const
{
  return accountTypes_;
}

const std::map<TemplateRef, TemplateDef>& Catalog::templates() const
{
  return templates_;
}

} // namespace ledger
