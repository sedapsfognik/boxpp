#include "ledger/core/catalog.h"

#include <stdexcept>

namespace ledger
{

namespace
{
template<class Map, class Def>
void insertUnique(Map& map, const typename Map::key_type& key, Def def, const char* what)
{
  if (!map.emplace(key, std::move(def)).second)
  {
    throw std::invalid_argument(std::string("duplicate ") + what);
  }
}

template<class Map>
const typename Map::mapped_type* find(const Map& map, const typename Map::key_type& key)
{
  auto it = map.find(key);
  return it == map.end() ? nullptr : &it->second;
}
} // namespace

void Catalog::addOwnerKind(OwnerKindDef def)
{
  auto id = def.id;
  insertUnique(ownerKinds_, id, std::move(def), "owner kind");
}

void Catalog::addRefKind(RefKindDef def)
{
  auto id = def.id;
  insertUnique(refKinds_, id, std::move(def), "ref kind");
}

void Catalog::addLinkKind(LinkKindDef def)
{
  auto id = def.id;
  insertUnique(linkKinds_, id, std::move(def), "link kind");
}

void Catalog::addAccountType(AccountTypeDef def)
{
  if (!ownerKind(def.ownerKind))
    throw std::invalid_argument("account type " + def.code + ": unknown owner kind");
  if (def.refKind && !refKind(*def.refKind))
    throw std::invalid_argument("account type " + def.code + ": unknown ref kind");
  if (accountTypeByCode(def.code))
    throw std::invalid_argument("duplicate account type code " + def.code);
  auto id = def.id;
  insertUnique(accountTypes_, id, std::move(def), "account type");
}

void Catalog::addTemplate(TemplateDef def)
{
  for (const auto& [from, to] : def.flows)
  {
    if (!accountType(from) || !accountType(to))
    {
      throw std::invalid_argument("template " + def.code + ": flow references an unknown account type");
    }
  }
  auto ref = def.ref;
  insertUnique(templates_, ref, std::move(def), "template");
}

TemplateDef& Catalog::mutableTemplate(TemplateRef ref)
{
  auto it = templates_.find(ref);
  if (it == templates_.end())
    throw std::invalid_argument("unknown template");
  return it->second;
}

void Catalog::setTemplateEnabled(TemplateRef ref, bool enabled)
{
  mutableTemplate(ref).enabled = enabled;
}
void Catalog::addBalanceLink(BalanceLinkDef def)
{
  if (!accountType(def.source) || !accountType(def.target))
    throw std::invalid_argument("balance link " + def.name + ": unknown account type");
  if (def.ratio == 0)
    throw std::invalid_argument("balance link " + def.name + ": ratio is 0");
  balanceLinks_.push_back(std::move(def));
}

const std::vector<BalanceLinkDef>& Catalog::balanceLinks() const
{
  return balanceLinks_;
}

void Catalog::restrictReasons(TemplateRef ref, std::set<ReasonCode> reasons)
{
  mutableTemplate(ref).reasons = std::move(reasons);
}
void Catalog::restrictServices(TemplateRef ref, std::set<std::string> services)
{
  mutableTemplate(ref).services = std::move(services);
}

const OwnerKindDef* Catalog::ownerKind(OwnerKindId id) const
{
  return find(ownerKinds_, id);
}
const RefKindDef* Catalog::refKind(RefKindId id) const
{
  return find(refKinds_, id);
}
const LinkKindDef* Catalog::linkKind(LinkKindId id) const
{
  return find(linkKinds_, id);
}
const AccountTypeDef* Catalog::accountType(AccountTypeId id) const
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
      return &def;
  }
  return nullptr;
}

std::optional<std::string> Catalog::checkKeyShape(const AccountKey& key) const
{
  const auto* type = accountType(key.type);
  if (!type)
    return "unknown account type " + std::to_string(key.type);
  const auto* owner = ownerKind(type->ownerKind);
  if (owner->hasOwnerId && key.owner == 0)
    return type->code + ": owner id required";
  if (!owner->hasOwnerId && key.owner != 0)
    return type->code + ": owner id must be 0";
  if (type->refKind && key.ref.empty())
    return type->code + ": ref required";
  if (!type->refKind && !key.ref.empty())
    return type->code + ": takes no ref";
  return std::nullopt;
}

const std::map<OwnerKindId, OwnerKindDef>& Catalog::ownerKinds() const
{
  return ownerKinds_;
}

const std::map<RefKindId, RefKindDef>& Catalog::refKinds() const
{
  return refKinds_;
}

const std::map<LinkKindId, LinkKindDef>& Catalog::linkKinds() const
{
  return linkKinds_;
}

const std::map<AccountTypeId, AccountTypeDef>& Catalog::accountTypes() const
{
  return accountTypes_;
}

const std::map<TemplateRef, TemplateDef>& Catalog::templates() const
{
  return templates_;
}

} // namespace ledger
