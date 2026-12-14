#include "ledger/core/Validation.hpp"

#include "JournalEntryDraftValidator.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/core/TemplatePermissions.hpp"

#include <set>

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
  const AccountTypeDef* const accountTypeDef = catalog.accountType(type);
  return accountTypeDef ? accountTypeDef->code().value() : ledger_api::toStringStd(type);
}

} // namespace

std::optional<std::string> validateTransfer(const Catalog& catalog, const TemplateDef& templateDef, const TransferLine& transfer, const bool reversal) noexcept
{
  if (transfer.from() == transfer.to())
  {
    return "transfer from and to are the same ledger account";
  }
  if (!sameMoneyConfig(transfer.from(), transfer.to()))
  {
    return "transfer crosses money configs (" + stableText(transfer.from()) + " -> " + stableText(transfer.to()) + ")";
  }
  if (const std::optional<std::string> error = catalog.checkAccountShape(transfer.from()))
  {
    return "from: " + *error;
  }
  if (const std::optional<std::string> error = catalog.checkAccountShape(transfer.to()))
  {
    return "to: " + *error;
  }
  const AccountType from = reversal ? transfer.to().type_id() : transfer.from().type_id();
  const AccountType to   = reversal ? transfer.from().type_id() : transfer.to().type_id();
  if (!allowsFlow(templateDef, from, to))
  {
    return "template " + templateDef.code().value() + " does not allow " + typeCode(catalog, transfer.from().type_id()) + " -> " +
           typeCode(catalog, transfer.to().type_id());
  }
  return std::nullopt;
}

std::optional<std::string> validateSpec(const Catalog& catalog, const JournalEntrySpec& spec, const ServiceName& service, const bool reversal) noexcept
{
  const TemplateDef* const templateDef = catalog.templateDef(JournalEntryDraftValidator::toJournalTemplateRef(spec));
  if (!templateDef)
  {
    return "unknown template " + ledger_api::toStringStd(spec.template_id()) + " v" + std::to_string(spec.template_version().value());
  }
  const std::string code = templateDef->code().value();
  if (!templateDef->enabled())
  {
    return "template " + code + " is disabled";
  }
  if (!reversal && !allowsReason(*templateDef, spec.reason_id()))
  {
    return "reason " + ledger_api::toStringStd(spec.reason_id()) + " not allowed for template " + code;
  }
  if (!allowsService(*templateDef, service))
  {
    return "service " + service.value() + " may not post template " + code;
  }
  if (templateDef->requires_actor() && (!spec.actor() || !spec.comment()))
  {
    return "template " + code + " requires an actor and a comment";
  }
  std::set<JournalEntryLink> seen;
  for (const JournalEntryLink& link : spec.links())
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
  for (const TransferLine& transfer : spec.transfers())
  {
    if (const std::optional<std::string> error = validateTransfer(catalog, *templateDef, transfer, reversal))
    {
      return error;
    }
  }
  for (const Account& account : spec.reads())
  {
    if (const std::optional<std::string> error = catalog.checkAccountShape(account))
    {
      return "read: " + *error;
    }
  }
  for (const Account& account : spec.close_after())
  {
    if (const std::optional<std::string> error = catalog.checkAccountShape(account))
    {
      return "close_after: " + *error;
    }
  }
  return std::nullopt;
}

} // namespace ledger
