#include "ledger/core/Catalog.hpp"

#include "JournalTemplateRefValidator.hpp"
#include "TemplateDefValidator.hpp"
#include "ledger/core/AsResult.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

namespace
{
std::string name(const AccountType type) noexcept
{
  return ledger_api::toStringStd(type);
}

std::string name(const JournalTemplateRef& ref) noexcept
{
  return ledger_api::toStringStd(ref.template_id()) + " v" + ref.template_version().toString();
}
} // namespace

std::optional<std::string> Catalog::fail(std::string error) noexcept
{
  errors_.push_back(error);
  return error;
}

std::optional<std::string> Catalog::addOwnerType(const OwnerTypeDef& definition) noexcept
{
  return ownerTypes_.emplace(definition.id(), definition).second ? std::nullopt : fail("duplicate owner type " + ledger_api::toStringStd(definition.id()));
}

std::optional<std::string> Catalog::addRefType(const RefTypeDef& definition) noexcept
{
  return refTypes_.emplace(definition.id(), definition).second ? std::nullopt : fail("duplicate ref type " + ledger_api::toStringStd(definition.id()));
}

std::optional<std::string> Catalog::addLinkType(const LinkTypeDef& definition) noexcept
{
  return linkTypes_.emplace(definition.id(), definition).second ? std::nullopt : fail("duplicate link type " + ledger_api::toStringStd(definition.id()));
}

std::optional<std::string> Catalog::addAccountType(const AccountTypeDef& definition) noexcept
{
  const std::string code = definition.code().value();
  if (!ownerType(definition.owner_type_id()))
  {
    return fail("account type " + code + ": unknown owner type");
  }
  if (definition.ref_type_id() && !refType(*definition.ref_type_id()))
  {
    return fail("account type " + code + ": unknown ref type");
  }
  const bool codeTaken = std::any_of(accountTypes_.begin(),
                                     accountTypes_.end(),
                                     [&definition](const std::pair<const AccountType, AccountTypeDef>& entry) noexcept
                                     {
                                       return entry.second.code() == definition.code();
                                     });
  if (codeTaken)
  {
    return fail("duplicate account type code " + code);
  }
  return accountTypes_.emplace(definition.id(), definition).second ? std::nullopt : fail("duplicate account type " + name(definition.id()));
}

std::optional<std::string> Catalog::addTemplate(const TemplateDef& definition) noexcept
{
  for (const AccountFlow& flow : definition.flows())
  {
    if (!accountType(flow.from_type_id()) || !accountType(flow.to_type_id()))
    {
      return fail("template " + definition.code().value() + ": flow references an unknown account type");
    }
  }
  const JournalTemplateRef ref = TemplateDefValidator::toJournalTemplateRef(definition);
  return templates_.emplace(ref, definition).second ? std::nullopt : fail("duplicate template " + name(ref));
}

std::optional<std::string> Catalog::addBalanceLink(const BalanceLink& link) noexcept
{
  const std::string linkName = link.name().value();
  if (!accountType(link.source_account_type_id()) || !accountType(link.target_account_type_id()))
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

std::optional<std::string> Catalog::addOwnerType(const Result<OwnerTypeDef>& definition) noexcept
{
  return definition.value ? addOwnerType(*definition.value) : fail("owner type: " + definition.error);
}

std::optional<std::string> Catalog::addRefType(const Result<RefTypeDef>& definition) noexcept
{
  return definition.value ? addRefType(*definition.value) : fail("ref type: " + definition.error);
}

std::optional<std::string> Catalog::addLinkType(const Result<LinkTypeDef>& definition) noexcept
{
  return definition.value ? addLinkType(*definition.value) : fail("link type: " + definition.error);
}

std::optional<std::string> Catalog::addAccountType(const Result<AccountTypeDef>& definition) noexcept
{
  return definition.value ? addAccountType(*definition.value) : fail("account type: " + definition.error);
}

std::optional<std::string> Catalog::addTemplate(const Result<TemplateDef>& definition) noexcept
{
  return definition.value ? addTemplate(*definition.value) : fail("template: " + definition.error);
}

std::optional<std::string> Catalog::addBalanceLink(const Result<BalanceLinkDef>& definition, BalanceLink::TargetMoneyConfig targetMoneyConfig) noexcept
{
  return definition.value ? addBalanceLink(BalanceLink(*definition.value, std::move(targetMoneyConfig))) : fail("balance link: " + definition.error);
}

std::optional<std::string> Catalog::changeTemplate(const JournalTemplateRef& ref, const std::function<void(TemplateDef::Fields&)>& change) noexcept
{
  const auto found = templates_.find(ref);
  if (found == templates_.end())
  {
    return fail("unknown template " + name(ref));
  }
  TemplateDef::Fields fields = found->second.fields();
  change(fields);
  const Result<TemplateDef> changed = asResult(TemplateDefValidator::create(fields));
  if (!changed.value)
  {
    return fail("template " + name(ref) + ": " + changed.error);
  }
  found->second = *changed.value;
  return std::nullopt;
}

std::optional<std::string> Catalog::setTemplateEnabled(const JournalTemplateRef& ref, const bool enabled) noexcept
{
  return changeTemplate(ref,
                        [enabled](TemplateDef::Fields& fields) noexcept
                        {
                          fields.enabled = enabled;
                        });
}

std::optional<std::string> Catalog::restrictReasons(const JournalTemplateRef& ref, const std::vector<UpdateBalanceReason>& reasons) noexcept
{
  return changeTemplate(ref,
                        [&reasons](TemplateDef::Fields& fields) noexcept
                        {
                          fields.reasons = reasons;
                        });
}

std::optional<std::string> Catalog::restrictServices(const JournalTemplateRef& ref, const std::vector<ServiceName>& services) noexcept
{
  return changeTemplate(ref,
                        [&services](TemplateDef::Fields& fields) noexcept
                        {
                          fields.services = services;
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
  return boxpp::valueAt(ownerTypes_, id);
}

const RefTypeDef* Catalog::refType(const RefType id) const noexcept
{
  return boxpp::valueAt(refTypes_, id);
}

const LinkTypeDef* Catalog::linkType(const LinkType id) const noexcept
{
  return boxpp::valueAt(linkTypes_, id);
}

const AccountTypeDef* Catalog::accountType(const AccountType id) const noexcept
{
  return boxpp::valueAt(accountTypes_, id);
}

const TemplateDef* Catalog::templateDef(const JournalTemplateRef& ref) const noexcept
{
  return boxpp::valueAt(templates_, ref);
}

std::optional<std::string> Catalog::checkAccountShape(const Account& account) const noexcept
{
  const AccountTypeDef* const type = accountType(account.type_id());
  if (!type)
  {
    return "unknown account type " + name(account.type_id());
  }
  const std::string code          = type->code().value();
  const OwnerTypeDef* const owner = ownerType(type->owner_type_id());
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
