#include "logic/core/Catalog.hpp"

#include "JournalEntryDraftValidator.hpp"
#include "LedgerOperationDefValidator.hpp"
#include "LedgerOperationRefValidator.hpp"
#include "logic/core/AsResult.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

namespace
{
std::string getName(const AccountType type) noexcept
{
  return ledger_api::toStringStd(type);
}

std::string getName(const LedgerOperationRef& ref) noexcept
{
  return ledger_api::toStringStd(ref.operationId()) + " v" + ref.operationVersion().toString();
}

// Both accounts in one money config.
bool sameMoneyConfig(const Account& fromAccount, const Account& toAccount) noexcept
{
  return fromAccount.moneyTypeId() == toAccount.moneyTypeId() && fromAccount.currencyId() == toAccount.currencyId();
}

// An account type by its code, or its enum name when the catalog doesn't describe it.
std::string getTypeCode(const AccountTypeDef* const accountTypeDef, const AccountType type) noexcept
{
  return accountTypeDef ? accountTypeDef->code().value() : ledger_api::toStringStd(type);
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

std::optional<std::string> Catalog::addAccountRefType(const AccountRefTypeDef& definition) noexcept
{
  return accountRefTypes_.emplace(definition.id(), definition).second ? std::nullopt
                                                                      : fail("duplicate account ref type " + ledger_api::toStringStd(definition.id()));
}

std::optional<std::string> Catalog::addLinkType(const LinkTypeDef& definition) noexcept
{
  return linkTypes_.emplace(definition.id(), definition).second ? std::nullopt : fail("duplicate link type " + ledger_api::toStringStd(definition.id()));
}

std::optional<std::string> Catalog::addAccountType(const AccountTypeDef& definition) noexcept
{
  const std::string code = definition.code().value();
  if (!getOwnerType(definition.ownerTypeId()))
  {
    return fail("account type " + code + ": unknown owner type");
  }

  if (definition.refTypeId() && !getAccountRefType(*definition.refTypeId()))
  {
    return fail("account type " + code + ": unknown account ref type");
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

  return accountTypes_.emplace(definition.id(), definition).second ? std::nullopt : fail("duplicate account type " + getName(definition.id()));
}

std::optional<std::string> Catalog::addOperation(const LedgerOperationDef& definition) noexcept
{
  for (const AccountFlow& flow : definition.flows())
  {
    if (!getAccountType(flow.fromTypeId()) || !getAccountType(flow.toTypeId()))
    {
      return fail("operation " + definition.code().value() + ": flow references an unknown account type");
    }
  }

  const LedgerOperationRef ref = LedgerOperationDefValidator::toLedgerOperationRef(definition);
  return operations_.emplace(ref, definition).second ? std::nullopt : fail("duplicate operation " + getName(ref));
}

std::optional<std::string> Catalog::addBalanceLink(const BalanceLink& link) noexcept
{
  const std::string linkName = link.name().value();
  if (!getAccountType(link.sourceAccountTypeId()) || !getAccountType(link.targetAccountTypeId()))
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

std::optional<std::string> Catalog::addAccountRefType(const Result<AccountRefTypeDef>& definition) noexcept
{
  return definition.value ? addAccountRefType(*definition.value) : fail("account ref type: " + definition.error);
}

std::optional<std::string> Catalog::addLinkType(const Result<LinkTypeDef>& definition) noexcept
{
  return definition.value ? addLinkType(*definition.value) : fail("link type: " + definition.error);
}

std::optional<std::string> Catalog::addAccountType(const Result<AccountTypeDef>& definition) noexcept
{
  return definition.value ? addAccountType(*definition.value) : fail("account type: " + definition.error);
}

std::optional<std::string> Catalog::addOperation(const Result<LedgerOperationDef>& definition) noexcept
{
  return definition.value ? addOperation(*definition.value) : fail("operation: " + definition.error);
}

std::optional<std::string> Catalog::addBalanceLink(const Result<BalanceLinkDef>& definition, BalanceLink::TargetMoneyConfig targetMoneyConfig) noexcept
{
  return definition.value ? addBalanceLink(BalanceLink(*definition.value, std::move(targetMoneyConfig))) : fail("balance link: " + definition.error);
}

std::optional<std::string> Catalog::changeOperation(const LedgerOperationRef& ref, const std::function<void(LedgerOperationDef::Fields&)>& change) noexcept
{
  const auto found = operations_.find(ref);
  if (found == operations_.end())
  {
    return fail("unknown operation " + getName(ref));
  }

  LedgerOperationDef::Fields fields = found->second.fields();
  change(fields);
  const Result<LedgerOperationDef> changed = asResult(LedgerOperationDefValidator::create(fields));
  if (!changed.value)
  {
    return fail("operation " + getName(ref) + ": " + changed.error);
  }

  found->second = *changed.value;
  return std::nullopt;
}

std::optional<std::string> Catalog::setOperationEnabled(const LedgerOperationRef& ref, const bool enabled) noexcept
{
  return changeOperation(ref,
                         [enabled](LedgerOperationDef::Fields& fields) noexcept
                         {
                           fields.enabled = enabled;
                         });
}

std::optional<std::string> Catalog::restrictReasons(const LedgerOperationRef& ref, const std::vector<UpdateBalanceReason>& reasons) noexcept
{
  return changeOperation(ref,
                         [&reasons](LedgerOperationDef::Fields& fields) noexcept
                         {
                           fields.reasons = reasons;
                         });
}

std::optional<std::string> Catalog::restrictServices(const LedgerOperationRef& ref, const std::vector<ServiceName>& services) noexcept
{
  return changeOperation(ref,
                         [&services](LedgerOperationDef::Fields& fields) noexcept
                         {
                           fields.services = services;
                         });
}

const std::vector<std::string>& Catalog::getErrors() const noexcept
{
  return errors_;
}

bool Catalog::ok() const noexcept
{
  return errors_.empty();
}

const std::vector<BalanceLink>& Catalog::getBalanceLinks() const noexcept
{
  return balanceLinks_;
}

const OwnerTypeDef* Catalog::getOwnerType(const OwnerType id) const noexcept
{
  return boxpp::valueAt(ownerTypes_, id);
}

const AccountRefTypeDef* Catalog::getAccountRefType(const AccountRefType id) const noexcept
{
  return boxpp::valueAt(accountRefTypes_, id);
}

const LinkTypeDef* Catalog::getLinkType(const LinkType id) const noexcept
{
  return boxpp::valueAt(linkTypes_, id);
}

const AccountTypeDef* Catalog::getAccountType(const AccountType id) const noexcept
{
  return boxpp::valueAt(accountTypes_, id);
}

const LedgerOperationDef* Catalog::getOperationDef(const LedgerOperationRef& ref) const noexcept
{
  return boxpp::valueAt(operations_, ref);
}

std::optional<std::string> Catalog::checkAccountShape(const Account& account) const noexcept
{
  const AccountTypeDef* const accountType = getAccountType(account.typeId());
  if (!accountType)
  {
    return "unknown account type " + getName(account.typeId());
  }

  const std::string code              = accountType->code().value();
  const OwnerTypeDef* const ownerType = getOwnerType(accountType->ownerTypeId());
  if (!ownerType)
  {
    return code + ": unknown owner type";
  }

  const bool hasOwner = account.ownerId().value() != 0;
  if (ownerType->hasOwnerId() && !hasOwner)
  {
    return code + ": owner id required";
  }

  if (!ownerType->hasOwnerId() && hasOwner)
  {
    return code + ": owner id must be 0";
  }

  const bool hasRef = !account.ref().value().empty();
  if (accountType->refTypeId() && !hasRef)
  {
    return code + ": ref required";
  }

  if (!accountType->refTypeId() && hasRef)
  {
    return code + ": takes no ref";
  }

  return std::nullopt;
}

std::optional<std::string> Catalog::checkTransfer(const LedgerOperationDef& definition, const TransferLine& transfer, const bool reversal) const noexcept
{
  if (transfer.from() == transfer.to())
  {
    return "transfer from and to are the same ledger account";
  }

  if (!sameMoneyConfig(transfer.from(), transfer.to()))
  {
    return "transfer crosses money configs (" + transfer.from().toJson() + " -> " + transfer.to().toJson() + ")";
  }

  if (const std::optional<std::string> error = checkAccountShape(transfer.from()))
  {
    return "from: " + *error;
  }

  if (const std::optional<std::string> error = checkAccountShape(transfer.to()))
  {
    return "to: " + *error;
  }

  const AccountType from = reversal ? transfer.to().typeId() : transfer.from().typeId();
  const AccountType to   = reversal ? transfer.from().typeId() : transfer.to().typeId();
  if (!allowsFlow(definition, from, to))
  {
    return "operation " + definition.code().value() + " does not allow " + getTypeCode(getAccountType(transfer.from().typeId()), transfer.from().typeId()) +
           " -> " + getTypeCode(getAccountType(transfer.to().typeId()), transfer.to().typeId());
  }

  return std::nullopt;
}

std::optional<std::string> Catalog::check(const JournalEntrySpec& spec, const ServiceName& service, const bool reversal) const noexcept
{
  const LedgerOperationDef* const operationDef = getOperationDef(JournalEntryDraftValidator::toLedgerOperationRef(spec));
  if (!operationDef)
  {
    return "unknown operation " + ledger_api::toStringStd(spec.operationId()) + " v" + spec.operationVersion().toString();
  }

  const std::string code = operationDef->code().value();
  if (!operationDef->enabled())
  {
    return "operation " + code + " is disabled";
  }

  if (!reversal && !allowsReason(*operationDef, spec.reasonId()))
  {
    return "reason " + ledger_api::toStringStd(spec.reasonId()) + " not allowed for operation " + code;
  }

  if (!allowsService(*operationDef, service))
  {
    return "service " + service.value() + " may not post operation " + code;
  }

  if (operationDef->requiresActor() && (!spec.actor() || !spec.comment()))
  {
    return "operation " + code + " requires an actor and a comment";
  }

  std::set<JournalEntryLink> seen;
  for (const JournalEntryLink& link : spec.links())
  {
    if (!getLinkType(link.typeId()))
    {
      return "unknown link type " + std::to_string(ledger_api::toInt(link.typeId()));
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

  for (const TransferLine& transfer : spec.transfers())
  {
    if (const std::optional<std::string> error = checkTransfer(*operationDef, transfer, reversal))
    {
      return error;
    }
  }

  for (const Account& account : spec.reads())
  {
    if (const std::optional<std::string> error = checkAccountShape(account))
    {
      return "read: " + *error;
    }
  }

  for (const Account& account : spec.closeAfter())
  {
    if (const std::optional<std::string> error = checkAccountShape(account))
    {
      return "close_after: " + *error;
    }
  }

  return std::nullopt;
}

bool Catalog::allowsFlow(const LedgerOperationDef& definition, const AccountType from, const AccountType to) noexcept
{
  return std::any_of(definition.flows().begin(),
                     definition.flows().end(),
                     [from, to](const AccountFlow& flow) noexcept
                     {
                       return flow.fromTypeId() == from && flow.toTypeId() == to;
                     });
}

bool Catalog::allowsReason(const LedgerOperationDef& definition, const UpdateBalanceReason reason) noexcept
{
  return definition.reasons().empty() || std::find(definition.reasons().begin(), definition.reasons().end(), reason) != definition.reasons().end();
}

bool Catalog::allowsService(const LedgerOperationDef& definition, const ServiceName& service) noexcept
{
  return definition.services().empty() || std::find(definition.services().begin(), definition.services().end(), service) != definition.services().end();
}

const std::map<OwnerType, OwnerTypeDef>& Catalog::getOwnerTypes() const noexcept
{
  return ownerTypes_;
}

const std::map<AccountRefType, AccountRefTypeDef>& Catalog::getAccountRefTypes() const noexcept
{
  return accountRefTypes_;
}

const std::map<LinkType, LinkTypeDef>& Catalog::getLinkTypes() const noexcept
{
  return linkTypes_;
}

const std::map<AccountType, AccountTypeDef>& Catalog::getAccountTypes() const noexcept
{
  return accountTypes_;
}

const std::map<LedgerOperationRef, LedgerOperationDef>& Catalog::getOperations() const noexcept
{
  return operations_;
}

} // namespace ledger
